package com.nawah.engine;

import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Date;
import java.util.List;
import java.util.Locale;

// What the editor did, in the order it did it: the console's content, with no
// Android in it so the tests can call it. A ring of the last two hundred lines,
// oldest dropped first, because a phone has no room for an endless log and the
// useful part is always the end.
public final class Console {

    private static final int CAPACITY = 200;
    private static final List<String> LINES = new ArrayList<String>();
    private static final SimpleDateFormat STAMP = new SimpleDateFormat("HH:mm:ss", Locale.US);

    private Console() {
    }

    public static synchronized void log(String line) {
        if (line == null || line.trim().isEmpty()) return;
        LINES.add(STAMP.format(new Date()) + "  " + line);
        while (LINES.size() > CAPACITY) LINES.remove(0);
    }

    public static synchronized List<String> lines() {
        return new ArrayList<String>(LINES);
    }

    public static synchronized void clear() {
        LINES.clear();
    }

    public static synchronized int size() {
        return LINES.size();
    }
}
