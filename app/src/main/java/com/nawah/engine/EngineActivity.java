package com.nawah.engine;

import android.app.AlertDialog;
import android.app.NativeActivity;
import android.content.DialogInterface;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.os.Bundle;
import android.os.Handler;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.SurfaceView;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.Toast;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileReader;
import java.io.FileWriter;
import java.util.Arrays;

// The engine's activity: the native GL surface, the project's row along the top,
// the piece bar and its adjust row along the bottom.
//
// Every word on screen comes from the engine: the piece list, the label under the
// bar and the street's name are engine state, not copies kept here. A street is
// saved and opened by the engine too, so the phone writes the same JSON the page
// writes and a street built in the browser opens here.
public class EngineActivity extends NativeActivity {

    // NativeActivity dlopens libmain.so itself, but that does not register it
    // with this class's loader, so the bar's native calls would not resolve.
    static {
        System.loadLibrary("main");
    }

    private native int nativePieceKindCount();
    private native String nativePieceKindLabel(int kind);
    private native String nativePieceKindPath(int kind);
    private native int nativePlaceInFront(String path);
    private native int nativeApplied();
    private native int nativePlaceResult();
    private native String nativePlaceError();
    private native int nativeSelected();
    private native String nativeSelectionText();
    private native int nativeNudge(double dx, double dz);
    private native int nativeTurn(double degrees);
    private native int nativeSnapSelected();
    private native int nativeSetSnap(int on);
    private native int nativePieceCount();
    private native String nativePiecePath(int index);
    private native int nativeClearPieces();
    private native String nativeStreetName();
    private native int nativeSetStreetName(String name);
    private native int nativeSaveStreet(String path);
    private native int nativeLoadStreet(String path);
    private native String nativeStreetError();

    private TextView overlay;
    private TextView label;
    private TextView nameChip;
    private LinearLayout bar;
    private LinearLayout barColumn;
    private LinearLayout topRow;
    private android.widget.PopupWindow barWindow;
    private android.widget.PopupWindow topWindow;
    private LinearLayout hubColumn;
    private android.widget.PopupWindow hubWindow;
    private boolean hubShownOnce;
    // How many sheets (panels and dialogs) are open right now: the chrome stays off
    // while one is up, and comes back when the last one closes.
    private int sheetDepth;
    private final Handler ui = new Handler();
    private final Button[] adjustButtons = new Button[7];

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
        // Nothing on top of the engine may take a touch: the platform layer only
        // sees an event if it reaches the native window underneath.
        overlay.setClickable(false);
        overlay.setFocusable(false);
        overlay.setFocusableInTouchMode(false);
        addContentView(overlay, new ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));

        buildPieceBar();
        buildTopRow();
        buildHub();

        // NativeActivity's content view is a SurfaceView, and a surface is its own
        // compositor layer: by default it is drawn over this window's views. The
        // chrome lives in popups above the activity instead, and the surface stays
        // below the window, so neither the bar nor the row is covered.
        ViewGroup content = (ViewGroup) findViewById(android.R.id.content);
        if (content != null) {
            for (int i = 0; i < content.getChildCount(); ++i) {
                if (content.getChildAt(i) instanceof SurfaceView) {
                    SurfaceView surface = (SurfaceView) content.getChildAt(i);
                    surface.setZOrderMediaOverlay(false);
                    surface.setZOrderOnTop(false);
                    surface.setFocusable(true);
                    surface.setFocusableInTouchMode(true);
                    surface.requestFocus();
                }
            }
        }
        refresh();
    }

    private int dp(float value) {
        return (int) (value * getResources().getDisplayMetrics().density + 0.5f);
    }

    private static GradientDrawable rounded(int colour, int radiusDp) {
        GradientDrawable shape = new GradientDrawable();
        shape.setColor(colour);
        shape.setCornerRadius(radiusDp * 2.0f);
        return shape;
    }

    private Button chromeButton(String text, float sizeSp, View.OnClickListener click) {
        Button button = new Button(this);
        button.setText(text);
        button.setTextSize(TypedValue.COMPLEX_UNIT_SP, sizeSp);
        button.setAllCaps(false);
        button.setTextColor(Color.rgb(28, 32, 38));
        button.setBackground(rounded(Color.rgb(255, 255, 255), 14));
        button.setPadding(dp(6), 0, dp(6), 0);
        button.setMinimumWidth(0);
        button.setMinWidth(0);
        button.setMinimumHeight(0);
        button.setMinHeight(0);
        button.setOnClickListener(click);
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.WRAP_CONTENT, dp(34));
        params.setMargins(dp(2), 0, dp(2), 0);
        button.setLayoutParams(params);
        return button;
    }

    // ---- the bottom: the label, the adjust row, the pieces -------------------

    private void buildPieceBar() {
        int count = 0;
        try {
            count = nativePieceKindCount();
        } catch (UnsatisfiedLinkError missing) {
            android.util.Log.e("NawahBar", "no native piece list: " + missing);
            count = 0;
        }
        android.util.Log.i("NawahBar", "piece kinds: " + count);
        if (count <= 0) return;

        LinearLayout column = new LinearLayout(this);
        column.setOrientation(LinearLayout.VERTICAL);
        column.setGravity(Gravity.CENTER_HORIZONTAL);
        column.setPadding(dp(10), 0, dp(10), dp(10));

        label = new TextView(this);
        label.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12f);
        label.setTextColor(Color.rgb(32, 36, 42));
        label.setGravity(Gravity.CENTER);
        label.setPadding(dp(16), dp(5), dp(16), dp(5));
        label.setBackground(rounded(Color.argb(232, 255, 255, 255), 18));
        column.addView(label);

        // The adjust row: the same steps the page offers - half a metre in each
        // direction, forty-five degrees each way, and محاذاة to put the piece back
        // on the grid. Disabled, not dead, while nothing is selected.
        LinearLayout adjust = new LinearLayout(this);
        adjust.setOrientation(LinearLayout.HORIZONTAL);
        adjust.setGravity(Gravity.CENTER);
        adjust.setBackground(rounded(Color.argb(236, 248, 249, 250), 20));
        adjust.setPadding(dp(6), dp(3), dp(6), dp(3));
        adjustButtons[0] = adjustButton(adjust, "▲", 0.0, -0.5, 0.0);
        adjustButtons[1] = adjustButton(adjust, "▼", 0.0, 0.5, 0.0);
        adjustButtons[2] = adjustButton(adjust, "◀", -0.5, 0.0, 0.0);
        adjustButtons[3] = adjustButton(adjust, "▶", 0.5, 0.0, 0.0);
        adjustButtons[4] = adjustButton(adjust, "↺", 0.0, 0.0, -45.0);
        adjustButtons[5] = adjustButton(adjust, "↻", 0.0, 0.0, 45.0);
        adjustButtons[6] = chromeButton("محاذاة", 12f, new View.OnClickListener() {
            @Override public void onClick(View v) { snapSelected(); }
        });
        adjust.addView(adjustButtons[6]);
        column.addView(adjust);

        bar = new LinearLayout(this);
        bar.setOrientation(LinearLayout.HORIZONTAL);
        bar.setGravity(Gravity.CENTER);
        bar.setBackground(rounded(Color.argb(236, 248, 249, 250), 22));
        bar.setPadding(dp(6), dp(4), dp(6), dp(4));
        for (int kind = 0; kind < count; ++kind) {
            final int which = kind;
            Button piece = chromeButton(nativePieceKindLabel(kind), 13f, new View.OnClickListener() {
                @Override public void onClick(View v) { place(which); }
            });
            piece.setBackground(rounded(Color.rgb(255, 255, 255), 16));
            bar.addView(piece);
        }
        column.addView(bar);

        barColumn = column;
        android.util.Log.i("NawahBar", "bar built, buttons: " + bar.getChildCount());
    }

    private Button adjustButton(LinearLayout row, String text, final double dx, final double dz,
                                final double turn) {
        Button button = chromeButton(text, 13f, new View.OnClickListener() {
            @Override public void onClick(View v) {
                if (turn != 0.0) {
                    final int before = nativeApplied();
                    act(before, nativeTurn(turn) != 0);
                } else {
                    final int before = nativeApplied();
                    act(before, nativeNudge(dx, dz) != 0);
                }
            }
        });
        button.setMinWidth(dp(30));
        row.addView(button);
        return button;
    }

    // ---- the top: HUB, the project's name, and what you do to a project ------

    private void buildTopRow() {
        topRow = new LinearLayout(this);
        topRow.setOrientation(LinearLayout.HORIZONTAL);
        topRow.setGravity(Gravity.CENTER_VERTICAL);
        topRow.setBackground(rounded(Color.argb(238, 248, 249, 250), 18));
        topRow.setPadding(dp(5), dp(3), dp(5), dp(3));

        topRow.addView(chromeButton("HUB", 12f, new View.OnClickListener() {
            @Override public void onClick(View v) { openHub(); }
        }));

        nameChip = new TextView(this);
        nameChip.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f);
        nameChip.setTextColor(Color.rgb(28, 32, 38));
        nameChip.setGravity(Gravity.CENTER);
        nameChip.setSingleLine(true);
        nameChip.setEllipsize(android.text.TextUtils.TruncateAt.END);
        nameChip.setBackground(rounded(Color.rgb(226, 236, 233), 14));
        nameChip.setPadding(dp(8), dp(6), dp(8), dp(6));
        nameChip.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { nameSheet(); }
        });
        LinearLayout.LayoutParams chip = new LinearLayout.LayoutParams(0, dp(34), 1.0f);
        chip.setMargins(dp(2), 0, dp(2), 0);
        topRow.addView(nameChip, chip);

        topRow.addView(chromeButton("شارع جديد", 11f, new View.OnClickListener() {
            @Override public void onClick(View v) { newStreet(); }
        }));
        topRow.addView(chromeButton("فتح", 11f, new View.OnClickListener() {
            @Override public void onClick(View v) { openSheet(); }
        }));
        topRow.addView(chromeButton("المتجر", 11f, new View.OnClickListener() {
            @Override public void onClick(View v) { storeSheet(); }
        }));
        topRow.addView(chromeButton("إعدادات", 11f, new View.OnClickListener() {
            @Override public void onClick(View v) { settingsSheet(); }
        }));
    }

    // ---- the hub: the app's face --------------------------------------------
    //
    // The floor with the ways in, the way a launcher puts them in front of you:
    // a street to start, the streets you saved, the store, the settings, and a
    // way straight back to the street already on the floor. Arabic throughout,
    // every card live, nothing on it unlabelled.
    private void buildHub() {
        LinearLayout hub = new LinearLayout(this);
        hub.setOrientation(LinearLayout.VERTICAL);
        hub.setGravity(Gravity.CENTER);
        // The light floor, faintly: the panel is translucent, so the engine's own
        // floor is still the thing behind the buttons.
        hub.setBackgroundColor(Color.argb(214, 228, 230, 232));
        hub.setPadding(dp(26), dp(8), dp(26), dp(6));

        TextView title = new TextView(this);
        title.setText("نواه");
        title.setTextSize(TypedValue.COMPLEX_UNIT_SP, 24f);
        title.setTextColor(Color.rgb(26, 30, 36));
        title.setGravity(Gravity.CENTER);
        hub.addView(title);

        TextView sub = new TextView(this);
        sub.setText("محرّر الشوارع");
        sub.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f);
        sub.setTextColor(Color.rgb(92, 98, 106));
        sub.setGravity(Gravity.CENTER);
        sub.setPadding(0, 0, 0, dp(6));
        hub.addView(sub);

        LinearLayout rowOne = hubRow();
        hubCard(rowOne, "شارع جديد", "ابدأ من الأرض", new Runnable() {
            @Override public void run() { dismissHub(); newStreet(); }
        });
        hubCard(rowOne, "شوارعي", "افتح شارعاً محفوظاً", new Runnable() {
            @Override public void run() { dismissHub(); openSheet(); }
        });
        hub.addView(rowOne);

        LinearLayout rowTwo = hubRow();
        hubCard(rowTwo, "المتجر", "قطع جديدة للشارع", new Runnable() {
            @Override public void run() { dismissHub(); storeSheet(); }
        });
        hubCard(rowTwo, "إعدادات", "الاسم والحفظ", new Runnable() {
            @Override public void run() { dismissHub(); settingsSheet(); }
        });
        hub.addView(rowTwo);

        Button resume = chromeButton("متابعة الشارع على الأرض", 13f, new View.OnClickListener() {
            @Override public void onClick(View v) { dismissHub(); }
        });
        resume.setBackground(rounded(Color.rgb(255, 255, 255), 18));
        LinearLayout.LayoutParams wide = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, dp(34));
        wide.setMargins(dp(4), dp(4), dp(4), 0);
        resume.setLayoutParams(wide);
        hub.addView(resume);

        TextView foot = new TextView(this);
        foot.setText("اختر شارعاً أو ابدأ واحداً · نواه ٠.٢");
        foot.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11f);
        foot.setTextColor(Color.rgb(110, 116, 124));
        foot.setGravity(Gravity.CENTER);
        foot.setPadding(0, dp(4), 0, 0);
        hub.addView(foot);

        hubColumn = hub;
    }

    private LinearLayout hubRow() {
        LinearLayout row = new LinearLayout(this);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER);
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        params.setMargins(0, dp(4), 0, dp(4));
        row.setLayoutParams(params);
        return row;
    }

    private void hubCard(LinearLayout row, String label, String caption, final Runnable action) {
        LinearLayout card = new LinearLayout(this);
        card.setOrientation(LinearLayout.VERTICAL);
        card.setGravity(Gravity.CENTER);
        card.setBackground(rounded(Color.rgb(255, 255, 255), 20));
        card.setPadding(dp(8), dp(6), dp(8), dp(6));
        card.setClickable(true);
        card.setFocusable(true);
        card.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { action.run(); }
        });

        TextView name = new TextView(this);
        name.setText(label);
        name.setTextSize(TypedValue.COMPLEX_UNIT_SP, 18f);
        name.setTextColor(Color.rgb(24, 28, 34));
        name.setGravity(Gravity.CENTER);
        card.addView(name);

        TextView note = new TextView(this);
        note.setText(caption);
        note.setTextSize(TypedValue.COMPLEX_UNIT_SP, 11f);
        note.setTextColor(Color.rgb(104, 110, 118));
        note.setGravity(Gravity.CENTER);
        note.setPadding(0, dp(2), 0, 0);
        card.addView(note);

        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(0, dp(74), 1.0f);
        params.setMargins(dp(5), 0, dp(5), 0);
        row.addView(card, params);
    }

    private void showHub() {
        if (hubColumn == null || isFinishing()) return;
        hideChrome();
        if (hubWindow == null) {
            hubWindow = new android.widget.PopupWindow(hubColumn,
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT);
            hubWindow.setClippingEnabled(false);
            hubWindow.setBackgroundDrawable(null);
            hubWindow.setTouchable(true);
            hubWindow.setFocusable(false);
            hubWindow.setOutsideTouchable(false);
        }
        if (hubWindow.isShowing()) return;
        try {
            hubWindow.showAtLocation(getWindow().getDecorView(), Gravity.CENTER, 0, 0);
        } catch (RuntimeException error) {
            android.util.Log.e("NawahBar", "hub window failed: " + error);
        }
        syncChrome();
    }

    private void dismissHub() {
        if (hubWindow != null && hubWindow.isShowing()) hubWindow.dismiss();
        syncChrome();
        refresh();
    }

    // Both rows live in their own windows, not in the activity's view tree: the GL
    // surface is composited above that tree whatever z-order it is given, so a
    // sibling view is invisible; a popup is a window above the activity and is
    // therefore above the surface. A PopupWindow cannot be reparented, so the
    // content is built once, before the window exists.
    private void showBarWindow() {
        if (barColumn == null || isFinishing()) return;
        if (barWindow == null) {
            barWindow = new android.widget.PopupWindow(barColumn,
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            barWindow.setClippingEnabled(false);
            barWindow.setBackgroundDrawable(null);
            barWindow.setTouchable(true);
            barWindow.setFocusable(false);
            barWindow.setOutsideTouchable(false);
        }
        if (barWindow.isShowing()) return;
        try {
            barWindow.showAtLocation(getWindow().getDecorView(), Gravity.BOTTOM, 0, 0);
        } catch (RuntimeException error) {
            android.util.Log.e("NawahBar", "bar window failed: " + error);
        }
    }

    private void showTopWindow() {
        if (topRow == null || isFinishing()) return;
        if (topWindow == null) {
            topWindow = new android.widget.PopupWindow(topRow,
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            topWindow.setClippingEnabled(false);
            topWindow.setBackgroundDrawable(null);
            topWindow.setTouchable(true);
            topWindow.setFocusable(false);
            topWindow.setOutsideTouchable(false);
        }
        if (topWindow.isShowing()) return;
        try {
            topWindow.showAtLocation(getWindow().getDecorView(), Gravity.TOP, 0, 0);
        } catch (RuntimeException error) {
            android.util.Log.e("NawahBar", "top window failed: " + error);
        }
    }

    private void hideChrome() {
        if (barWindow != null && barWindow.isShowing()) barWindow.dismiss();
        if (topWindow != null && topWindow.isShowing()) topWindow.dismiss();
    }

    private void showChrome() {
        showBarWindow();
        showTopWindow();
    }

    // One place decides whether the editor's chrome is on screen. The hub and the
    // sheets are windows of their own that cover it, and a focus change used to
    // bring the chrome back on top of a hub that was still up: the hub's own bar
    // ended up underneath the piece row and taps aimed at it were swallowed. Every
    // path that opens or closes a covering window calls this instead of showing or
    // hiding the chrome itself.
    private void syncChrome() {
        boolean covered = sheetDepth > 0 || (hubWindow != null && hubWindow.isShowing());
        if (covered) hideChrome(); else showChrome();
    }

    // The sheet is up before the chrome goes away. Hiding it on the line after
    // show() left the floor bare for as long as the dialog window took to appear,
    // which on this emulator was more than a second. The post runs after the
    // dialog's first layout pass, so what is on screen is the sheet, never nothing.
    private void sheetOpenedWhenDrawn(final android.app.Dialog dialog) {
        android.view.Window window = dialog.getWindow();
        View decor = window == null ? null : window.getDecorView();
        if (decor == null) { sheetOpened(); return; }
        decor.post(new Runnable() {
            @Override public void run() { sheetOpened(); }
        });
    }

    private void sheetOpened() { sheetDepth++; syncChrome(); }

    private void sheetClosed() { if (sheetDepth > 0) sheetDepth--; syncChrome(); }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (!hasFocus) return;
        syncChrome();
        // The app opens on its home screen, not on a toolbar: the floor with the
        // ways in. Once per launch; HUB brings it back.
        if (!hubShownOnce) {
            hubShownOnce = true;
            showHub();
        }
        getWindow().getDecorView().setSystemUiVisibility(
                View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                        | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                        | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                        | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                        | View.SYSTEM_UI_FLAG_FULLSCREEN
                        | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
    }

    // ---- placing and adjusting ----------------------------------------------

    // Placing is two steps: the engine records the request, then the frame loop
    // applies it. Loading a piece means reading a file and uploading textures, so
    // the bar asks and then watches, instead of blocking the UI thread.
    private void place(int kind) {
        final String path = nativePieceKindPath(kind);
        final int before = nativeApplied();
        if (nativePlaceInFront(path) == 0) {
            if (label != null) label.setText("لم يتم وضع القطعة");
            return;
        }
        if (label != null) label.setText("جارٍ وضع القطعة…");
        waitForApply(before, 0);
    }

    private void snapSelected() {
        final int before = nativeApplied();
        if (nativeSnapSelected() == 0) {
            refresh();
            return;
        }
        waitForApply(before, 0);
    }

    private void act(int before, boolean queued) {
        if (!queued) {
            refresh();
            return;
        }
        waitForApply(before, 0);
    }

    private void waitForApply(final int before, final int attempt) {
        if (attempt > 40) {
            if (label != null) label.setText("لم يستجب المحرك");
            return;
        }
        ui.postDelayed(new Runnable() {
            @Override public void run() {
                if (nativeApplied() == before) {
                    waitForApply(before, attempt + 1);
                    return;
                }
                if (nativePlaceResult() != 1) {
                    String why = nativePlaceError();
                    if (label != null) label.setText("لم يتم وضع القطعة: " + why);
                }
                refresh();
            }
        }, 150);
    }

    // Everything the chrome says comes from here: the label the engine built for
    // the piece it placed, whether the adjust row has a piece to act on, and the
    // name of the street on disk.
    private void refresh() {
        if (label != null) label.setText(nativeSelectionText());
        boolean has = nativeSelected() > 0;
        for (Button button : adjustButtons) {
            if (button == null) continue;
            button.setEnabled(has);
            button.setAlpha(has ? 1.0f : 0.4f);
        }
        if (nameChip != null) nameChip.setText(nativeStreetName());
    }

    // ---- a project: name it, save it, open it -------------------------------

    private File streetsDir() {
        File dir = new File(getFilesDir(), "streets");
        if (!dir.exists()) dir.mkdirs();
        return dir;
    }

    private static String fileNameFor(String name) {
        String safe = name.trim().replaceAll("[\\\\/:*?\"<>|\\s]+", "_");
        if (safe.isEmpty()) safe = "street";
        return safe + ".json";
    }

    private boolean saveStreet(boolean quiet) {
        File file = new File(streetsDir(), fileNameFor(nativeStreetName()));
        int ok = nativeSaveStreet(file.getAbsolutePath());
        if (!quiet) {
            toast(ok == 1 ? "حُفظ: " + nativeStreetName() : "لم يُحفظ: " + nativeStreetError());
        }
        refresh();
        return ok == 1;
    }

    private void newStreet() {
        // The street on screen is written under its own name first: a new street
        // is never a way to lose the one you were building.
        if (nativePieceCount() > 0) saveStreet(true);
        nativeClearPieces();
        int n = 1;
        while (new File(streetsDir(), fileNameFor("شارع " + n)).exists()) ++n;
        nativeSetStreetName("شارع " + n);
        refresh();
        toast("شارع جديد: " + nativeStreetName());
    }

    private void nameSheet() {
        LinearLayout box = sheetBox();
        TextView note = sheetNote("الاسم الذي يُحفظ به هذا الشارع.");
        box.addView(note);
        final EditText input = new EditText(this);
        input.setSingleLine(true);
        input.setText(nativeStreetName());
        input.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16f);
        box.addView(input);
        // The button has to be in the builder: a button added after show() has no
        // view to appear in, which is a save dialog with no save on it.
        showSheet("اسم الشارع", box, "حفظ", new DialogInterface.OnClickListener() {
            @Override public void onClick(DialogInterface d, int which) {
                String name = input.getText().toString().trim();
                if (name.isEmpty()) name = "شارع 1";
                nativeSetStreetName(name);
                saveStreet(false);
            }
        });
    }

    private void openSheet() {
        LinearLayout box = sheetBox();
        File[] files = streetsDir().listFiles();
        if (files == null || files.length == 0) {
            box.addView(sheetNote("لا توجد شوارع محفوظة بعد. اضغط اسم الشارع في الأعلى، اكتب اسماً، ثم احفظ."));
            showPanel("فتح شارع", box);
            return;
        }
        Arrays.sort(files);
        box.addView(sheetNote("اضغط شارعاً لفتحه. الشارع الحالي يُحفظ أولاً."));
        final android.app.Dialog[] holder = new android.app.Dialog[1];
        for (final File file : files) {
            Button row = sheetButton(readName(file) + "  ·  " + readCount(file) + " قطعة");
            row.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    if (holder[0] != null) holder[0].dismiss();
                    openStreet(file);
                }
            });
            box.addView(row);
        }
        holder[0] = showPanel("فتح شارع", box);
    }

    private void openStreet(File file) {
        if (nativePieceCount() > 0) saveStreet(true);
        if (nativeLoadStreet(file.getAbsolutePath()) == 1) {
            toast("فُتح: " + nativeStreetName());
            waitForPieces(0);
        } else {
            toast("لم يُفتح: " + nativeStreetError());
        }
    }

    // A street comes back one piece per frame, so the label and the count settle
    // a few frames after the open returns.
    private void waitForPieces(final int attempt) {
        refresh();
        if (attempt > 25) return;
        ui.postDelayed(new Runnable() {
            @Override public void run() { waitForPieces(attempt + 1); }
        }, 150);
    }

    // Six pieces, two to a row, in a panel of its own. An AlertDialog sizes
    // itself to its content, so on a 480-tall screen it cut the last row off
    // instead of scrolling it; a panel that fills the screen cannot do that.
    private void storeSheet() {
        LinearLayout body = sheetBox();
        body.addView(sheetNote("كل قطعة تُوضع أمام الكاميرا، مثل زر الشريط في الأسفل."));
        final android.app.Dialog[] holder = new android.app.Dialog[1];
        final int count = nativePieceKindCount();
        LinearLayout row = null;
        for (int kind = 0; kind < count; ++kind) {
            if (kind % 2 == 0) {
                row = new LinearLayout(this);
                row.setOrientation(LinearLayout.HORIZONTAL);
                row.setGravity(Gravity.CENTER);
                body.addView(row);
            }
            final int which = kind;
            LinearLayout cell = new LinearLayout(this);
            cell.setOrientation(LinearLayout.VERTICAL);
            cell.setGravity(Gravity.CENTER);
            cell.setPadding(dp(6), dp(2), dp(6), dp(2));
            TextView name = new TextView(this);
            name.setText(nativePieceKindLabel(kind));
            name.setTextSize(TypedValue.COMPLEX_UNIT_SP, 15f);
            name.setTextColor(Color.rgb(28, 32, 38));
            name.setGravity(Gravity.CENTER);
            cell.addView(name);
            Button put = chromeButton("ضع", 12f, new View.OnClickListener() {
                @Override public void onClick(View v) {
                    if (holder[0] != null) holder[0].dismiss();
                    place(which);
                }
            });
            cell.addView(put);
            row.addView(cell, new LinearLayout.LayoutParams(0,
                    ViewGroup.LayoutParams.WRAP_CONTENT, 1.0f));
        }
        body.addView(sheetNote("الموديلات من Poly Pizza و Khronos glTF-Sample-Assets — رخصة CC BY."));
        holder[0] = showPanel("المتجر", body);
    }

    private void settingsSheet() {
        LinearLayout box = sheetBox();
        box.addView(sheetNote("الاسم والقطعة: ما يُحفظ وما يُفتح."));
        final EditText input = new EditText(this);
        input.setSingleLine(true);
        input.setText(nativeStreetName());
        input.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16f);
        box.addView(input);

        LinearLayout actions = new LinearLayout(this);
        actions.setOrientation(LinearLayout.HORIZONTAL);
        Button save = chromeButton("احفظ الشارع", 13f, new View.OnClickListener() {
            @Override public void onClick(View v) {
                String name = input.getText().toString().trim();
                if (name.isEmpty()) name = "شارع 1";
                nativeSetStreetName(name);
                saveStreet(false);
            }
        });
        actions.addView(save);
        final AlertDialog[] holder = new AlertDialog[1];
        Button wipe = chromeButton("شارع فارغ", 13f, new View.OnClickListener() {
            @Override public void onClick(View v) {
                nativeClearPieces();
                refresh();
                toast("أُفرغ الشارع: " + nativeStreetName());
                if (holder[0] != null) holder[0].dismiss();
            }
        });
        actions.addView(wipe);
        box.addView(actions);
        box.addView(sheetNote("القطعة الحالية: " + nativeSelectionText()));
        // A numeral inside an Arabic line is reordered by bidi, and the device renders
        // it in Arabic-Indic digits; the version is spelled out so nothing can flip.
        box.addView(sheetNote("Nawah — نسخة الهاتف، الإصدار الثاني"));
        holder[0] = showSheet("إعدادات", box);
    }

    private void openHub() {
        showHub();
    }

    // ---- sheets -------------------------------------------------------------

    private LinearLayout sheetBox() {
        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setPadding(dp(18), dp(6), dp(18), dp(6));
        return box;
    }

    private TextView sheetNote(String text) {
        TextView view = new TextView(this);
        view.setText(text);
        view.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12f);
        view.setTextColor(Color.rgb(90, 96, 104));
        view.setPadding(0, dp(6), 0, dp(6));
        return view;
    }

    private Button sheetButton(String text) {
        Button button = new Button(this);
        button.setText(text);
        button.setTextSize(TypedValue.COMPLEX_UNIT_SP, 14f);
        button.setAllCaps(false);
        button.setTextColor(Color.rgb(28, 32, 38));
        button.setBackground(rounded(Color.rgb(240, 243, 245), 12));
        return button;
    }

    // A sheet's list can be taller than an 800x480 screen: the store's six pieces
    // already were, and the last rows fell off the bottom. Every sheet scrolls.
    private View scrollable(View content) {
        android.widget.ScrollView scroller = new android.widget.ScrollView(this);
        scroller.addView(content, new ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        // A ScrollView with wrap_content inside a dialog grows past the screen and
        // is cut off instead of scrolling: it needs a height to scroll inside. Six
        // pieces and a credit line were already taller than this screen.
        int screen = getResources().getDisplayMetrics().heightPixels;
        int height = (int) (screen * 0.55f);
        scroller.setLayoutParams(new ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, height));
        return scroller;
    }

    // A screen of its own: header with the title and إغلاق always visible, body
    // fills what is left and scrolls inside it if it ever has to.
    private android.app.Dialog showPanel(String title, View body) {
        final android.app.Dialog dialog = new android.app.Dialog(this,
                android.R.style.Theme_Material_Light_NoActionBar);
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setBackgroundColor(Color.rgb(248, 249, 250));
        root.setPadding(dp(12), dp(8), dp(12), dp(8));

        LinearLayout head = new LinearLayout(this);
        head.setOrientation(LinearLayout.HORIZONTAL);
        head.setGravity(Gravity.CENTER_VERTICAL);
        TextView heading = new TextView(this);
        heading.setText(title);
        heading.setTextSize(TypedValue.COMPLEX_UNIT_SP, 18f);
        heading.setTextColor(Color.rgb(28, 32, 38));
        head.addView(heading, new LinearLayout.LayoutParams(0,
                ViewGroup.LayoutParams.WRAP_CONTENT, 1.0f));
        head.addView(chromeButton("إغلاق", 12f, new View.OnClickListener() {
            @Override public void onClick(View v) { dialog.dismiss(); }
        }));
        root.addView(head);

        android.widget.ScrollView scroller = new android.widget.ScrollView(this);
        scroller.addView(body, new ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        root.addView(scroller, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, 0, 1.0f));

        dialog.setContentView(root);
        dialog.setOnDismissListener(new DialogInterface.OnDismissListener() {
            @Override public void onDismiss(DialogInterface d) { sheetClosed(); }
        });
        dialog.show();
        android.view.Window window = dialog.getWindow();
        if (window != null) {
            window.setLayout(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT);
        }
        sheetOpenedWhenDrawn(dialog);
        return dialog;
    }

    private AlertDialog showSheet(String title, View content, String positiveLabel,
                                  DialogInterface.OnClickListener positive) {
        final AlertDialog dialog = new AlertDialog.Builder(this,
                android.R.style.Theme_Material_Light_Dialog_Alert)
                .setTitle(title)
                .setView(scrollable(content))
                .setPositiveButton(positiveLabel, positive)
                .setNegativeButton("إغلاق", null)
                .create();
        dialog.setOnDismissListener(new DialogInterface.OnDismissListener() {
            @Override public void onDismiss(DialogInterface d) { sheetClosed(); }
        });
        dialog.show();
        sheetOpenedWhenDrawn(dialog);
        return dialog;
    }

    private AlertDialog showSheet(String title, View content) {
        final AlertDialog dialog = new AlertDialog.Builder(this,
                android.R.style.Theme_Material_Light_Dialog_Alert)
                .setTitle(title)
                .setView(scrollable(content))
                .setNegativeButton("إغلاق", null)
                .create();
        dialog.setOnDismissListener(new DialogInterface.OnDismissListener() {
            @Override public void onDismiss(DialogInterface d) { sheetClosed(); }
        });
        dialog.show();
        sheetOpenedWhenDrawn(dialog);
        return dialog;
    }

    private String readName(File file) {
        try {
            JSONObject json = new JSONObject(readAll(file));
            String name = json.optString("name", "");
            if (!name.isEmpty()) return name;
        } catch (Exception ignored) {
        }
        return file.getName().replace(".json", "");
    }

    private int readCount(File file) {
        try {
            JSONObject json = new JSONObject(readAll(file));
            JSONArray pieces = json.optJSONArray("pieces");
            return pieces == null ? 0 : pieces.length();
        } catch (Exception ignored) {
            return 0;
        }
    }

    private static String readAll(File file) {
        StringBuilder text = new StringBuilder();
        try {
            BufferedReader reader = new BufferedReader(new FileReader(file));
            String line;
            while ((line = reader.readLine()) != null) text.append(line).append('\n');
            reader.close();
        } catch (Exception ignored) {
        }
        return text.toString();
    }

    private void toast(String text) {
        Toast.makeText(this, text, Toast.LENGTH_SHORT).show();
    }

    // ---- the engine's own reports -------------------------------------------

    public void setEngineStatus(final String text) {
        runOnUiThread(new Runnable() {
            @Override public void run() {
                if (overlay == null) return;
                overlay.setText(text);
                overlay.setVisibility(TextView.VISIBLE);
            }
        });
    }

    public void showToast(final String text) {
        runOnUiThread(new Runnable() {
            @Override public void run() { toast(text); }
        });
    }

    public void showAndFinish(final String text) {
        runOnUiThread(new Runnable() {
            @Override public void run() {
                if (overlay != null) {
                    overlay.setText(text);
                    overlay.setVisibility(TextView.VISIBLE);
                }
                new Handler(getMainLooper()).postDelayed(new Runnable() {
                    @Override public void run() { finish(); }
                }, 12000);
            }
        });
    }

    public void engineFirstFrame() {
        runOnUiThread(new Runnable() {
            @Override public void run() {
                if (overlay != null) overlay.setVisibility(TextView.GONE);
            }
        });
    }
}
