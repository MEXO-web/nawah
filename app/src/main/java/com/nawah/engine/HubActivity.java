package com.nawah.engine;

import android.app.Activity;
import android.content.Intent;
import android.graphics.Color;
import android.os.Bundle;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.AdapterView;
import android.widget.BaseAdapter;
import android.widget.LinearLayout;
import android.widget.ListView;
import android.widget.TextView;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileReader;
import java.io.FileWriter;
import java.io.IOException;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

// The hub: what the app opens to. A list of the scenes the app carries plus any
// it has been given, and the last thing that went wrong, in words, on the screen.
//
// This exists so the app can never show a bare black window again. The 3D is a
// second activity that starts from a tap here; if it cannot draw, the reason is
// written back into this list instead of into a void.
public class HubActivity extends Activity {

    // A scene the list can open: the path the engine understands, and a label.
    private static final class Scene {
        final String path;
        final String label;
        Scene(String path, String label) { this.path = path; this.label = label; }
    }

    private final List<Scene> scenes = new ArrayList<>();
    private SceneAdapter adapter;
    private TextView statusView;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);

        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setBackgroundColor(Color.rgb(20, 23, 28));

        TextView title = new TextView(this);
        title.setText("Nawah");
        title.setTextColor(Color.WHITE);
        title.setTextSize(28f);
        title.setPadding(48, 56, 48, 4);
        root.addView(title);

        TextView subtitle = new TextView(this);
        subtitle.setText("Projects");
        subtitle.setTextColor(Color.rgb(140, 200, 190));
        subtitle.setTextSize(14f);
        subtitle.setPadding(48, 0, 48, 24);
        root.addView(subtitle);

        ListView list = new ListView(this);
        adapter = new SceneAdapter();
        list.setAdapter(adapter);
        list.setDivider(null);
        list.setOnItemClickListener(new AdapterView.OnItemClickListener() {
            @Override
            public void onItemClick(AdapterView<?> parent, View view, int position, long id) {
                open(scenes.get(position));
            }
        });
        root.addView(list, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));

        statusView = new TextView(this);
        statusView.setTextColor(Color.rgb(200, 200, 200));
        statusView.setTextSize(12f);
        statusView.setPadding(48, 24, 48, 40);
        root.addView(statusView);

        setContentView(root);
        loadScenes();
    }

    @Override
    protected void onResume() {
        super.onResume();
        // Coming back from the engine is exactly when the last failure, if there
        // was one, has been written. Read it every time rather than cache it.
        showLastResult();
    }

    private void loadScenes() {
        scenes.clear();

        // What the APK carries, but only what can actually open. A row that
        // leads to a failure is worse than a row that is not there.
        try {
            String[] names = getAssets().list("scenes");
            if (names != null) {
                for (String name : names) {
                    if (!name.endsWith(".nawah")) continue;
                    String path = "scenes/" + name;
                    if (!opens(path)) continue;
                    scenes.add(new Scene(path, name.substring(0, name.length() - 6)));
                }
            }
        } catch (IOException ignored) {
            // No assets list is not a reason to show an empty screen: the files
            // directory may still have scenes in it.
        }

        // What has been put in the app's own storage since.
        File[] stored = new File(getFilesDir(), "scenes").listFiles();
        if (stored != null) {
            for (File file : stored) {
                if (file.isFile() && file.getName().endsWith(".nawah")) {
                    scenes.add(new Scene("scenes/" + file.getName(),
                            file.getName().substring(0, file.getName().length() - 6)));
                }
            }
        }

        Collections.sort(scenes, (a, b) -> a.label.compareToIgnoreCase(b.label));
        adapter.notifyDataSetChanged();
        if (scenes.isEmpty()) {
            statusView.setText("No scenes found in this build.");
        }
    }

    // Does every file this scene names exist where the engine will look? The
    // engine skips a model it cannot read, and if all of them are missing it
    // stops, so a scene that cannot open must not appear in the list.
    private boolean opens(String scenePath) {
        java.io.InputStream stream = null;
        try {
            stream = getAssets().open(scenePath);
            BufferedReader reader = new BufferedReader(new java.io.InputStreamReader(stream));
            String line;
            while ((line = reader.readLine()) != null) {
                line = line.trim();
                if (!line.startsWith("model ")) continue;
                String[] parts = line.split("\\s+");
                if (parts.length < 2) continue;
                // A scene names its models from the repository root
                // ("scenes/street/road-straight-20.glb"), so that is tried
                // first; a scene that names them relative to itself still works.
                String asWritten = resolve("scene.nawah", parts[1]);
                String fromScene = resolve(scenePath, parts[1]);
                if (!assetExists(asWritten) && !assetExists(fromScene)) return false;
            }
            return true;
        } catch (IOException error) {
            return false;
        } finally {
            try { if (stream != null) stream.close(); } catch (IOException ignored) { }
        }
    }

    // Resolve a path the way the engine does: relative to the scene's folder,
    // with "." and ".." collapsed, because an APK's assets have no directories
    // to walk up.
    private static String resolve(String scenePath, String modelPath) {
        String base = scenePath.contains("/")
                ? scenePath.substring(0, scenePath.lastIndexOf('/') + 1) : "";
        String combined = modelPath.startsWith("/") ? modelPath.substring(1) : base + modelPath;
        java.util.ArrayList<String> segments = new java.util.ArrayList<>();
        for (String segment : combined.split("/")) {
            if (segment.isEmpty() || segment.equals(".")) continue;
            if (segment.equals("..")) {
                if (!segments.isEmpty()) segments.remove(segments.size() - 1);
            } else {
                segments.add(segment);
            }
        }
        StringBuilder out = new StringBuilder();
        for (int i = 0; i < segments.size(); ++i) {
            if (i > 0) out.append('/');
            out.append(segments.get(i));
        }
        return out.toString();
    }

    private boolean assetExists(String path) {
        try {
            getAssets().open(path).close();
            return true;
        } catch (IOException missing) {
            return false;
        }
    }

    private void open(Scene scene) {
        // The engine reads its scene from NAWAH_SCENE, which a phone cannot set.
        // A one-line file is the whole handshake: no JNI, and it is inspectable.
        try (FileWriter writer = new FileWriter(new File(getFilesDir(), "scene.txt"))) {
            writer.write(scene.path);
        } catch (IOException error) {
            statusView.setText("Could not record the scene to open: " + error.getMessage());
            return;
        }

        Intent intent = new Intent();
        intent.setClassName(this, "com.nawah.engine.EngineActivity");
        startActivity(intent);
    }

    private void showLastResult() {
        // The engine writes its first failure to this file the moment it happens,
        // so it is there even if the run never got far enough to write a log.
        File reported = new File(getFilesDir(), "last-error.txt");
        if (reported.exists()) {
            String text = null;
            try (BufferedReader reader = new BufferedReader(new FileReader(reported))) {
                String line;
                while ((line = reader.readLine()) != null) {
                    if (!line.trim().isEmpty()) text = line.trim();
                }
            } catch (IOException ignored) {
                text = null;
            }
            if (text != null) {
                statusView.setText(text);
                statusView.setTextColor(Color.rgb(255, 160, 140));
                return;
            }
        }

        File log = new File(getFilesDir(), "nawah.log");
        if (!log.exists()) {
            statusView.setText(scenes.size() + " scene(s). Tap one to open it.");
            return;
        }

        String last = null;
        boolean failed = false;
        try (BufferedReader reader = new BufferedReader(new FileReader(log))) {
            String line;
            while ((line = reader.readLine()) != null) {
                if (line.trim().isEmpty()) continue;
                last = line.trim();
                if (line.contains("engine:") || line.contains("could not") || line.contains("failed")) {
                    failed = true;
                }
            }
        } catch (IOException ignored) {
            last = null;
        }

        if (last == null) {
            statusView.setText(scenes.size() + " scene(s). Tap one to open it.");
        } else if (failed) {
            statusView.setText("Last run stopped: " + last);
            statusView.setTextColor(Color.rgb(255, 160, 140));
        } else {
            statusView.setText("Last run: " + last);
            statusView.setTextColor(Color.rgb(200, 200, 200));
        }
    }

    // Two lines a row: the scene's name, and the path the engine will open.
    private final class SceneAdapter extends BaseAdapter {
        @Override public int getCount() { return scenes.size(); }
        @Override public Object getItem(int position) { return scenes.get(position); }
        @Override public long getItemId(int position) { return position; }

        @Override
        public View getView(int position, View recycled, ViewGroup parent) {
            LinearLayout row;
            if (recycled instanceof LinearLayout) {
                row = (LinearLayout) recycled;
            } else {
                row = new LinearLayout(HubActivity.this);
                row.setOrientation(LinearLayout.VERTICAL);
                row.setPadding(48, 24, 48, 24);
                TextView name = new TextView(HubActivity.this);
                name.setTextColor(Color.WHITE);
                name.setTextSize(18f);
                name.setId(android.R.id.text1);
                TextView path = new TextView(HubActivity.this);
                path.setTextColor(Color.rgb(130, 140, 150));
                path.setTextSize(11f);
                path.setId(android.R.id.text2);
                row.addView(name);
                row.addView(path);
            }

            Scene scene = scenes.get(position);
            ((TextView) row.findViewById(android.R.id.text1)).setText(scene.label);
            ((TextView) row.findViewById(android.R.id.text2)).setText(scene.path);
            return row;
        }
    }
}
