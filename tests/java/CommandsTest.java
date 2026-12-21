package com.nawah.engine;

// The editor's command table, called directly: no device, no GL, no Android.
//
// These are the checks that must fail when the table goes wrong. Every command
// the menu can show is either live or carries a reason; a reason is never empty
// and never "ok"; the rows are in groups; and the state decides them, so an
// empty floor disables the same rows an empty floor should.
public final class CommandsTest {

    private static int checks = 0;
    private static int failures = 0;

    private static void check(boolean ok, String what) {
        ++checks;
        if (ok) {
            System.out.println("  ok    " + what);
        } else {
            ++failures;
            System.out.println("  FAIL  " + what);
        }
    }

    public static void main(String[] args) {
        System.out.println("commands");

        java.util.List<Commands.Item> items = Commands.all();
        check(items.size() >= 15, "the table has the editor's commands in it");

        java.util.Set<String> ids = new java.util.HashSet<String>();
        boolean allLabelled = true;
        boolean allGrouped = true;
        for (Commands.Item item : items) {
            if (item.label == null || item.label.trim().isEmpty()) allLabelled = false;
            if (item.group == null || item.group.trim().isEmpty()) allGrouped = false;
            ids.add(item.id);
        }
        check(allLabelled, "every row has an Arabic label");
        check(allGrouped, "every row belongs to a group");
        check(ids.size() == items.size(), "no command id appears twice");

        Commands.State empty = new Commands.State(false, 0, 0, "");
        Commands.State working = new Commands.State(true, 3, 2, "شارع 1");

        check("لا توجد شوارع محفوظة بعد".equals(Commands.reason("open", empty)),
                "opening with nothing saved says so");
        check(Commands.reason("open", working) == null, "opening with saved streets is live");
        check("اكتب اسماً للشارع أولاً".equals(Commands.reason("save", empty)),
                "saving without a name says so");
        check(Commands.reason("save", working) == null, "saving with a name is live");
        check("اختر قطعة أولاً".equals(Commands.reason("snap", empty)),
                "snapping with no selection says so");
        check(Commands.reason("snap", working) == null, "snapping with a selection is live");
        check("الأرض فارغة بالفعل".equals(Commands.reason("clear", empty)),
                "clearing an empty floor says so");
        check(Commands.reason("clear", working) == null, "clearing a floor with pieces is live");
        check(Commands.reason("delete", working) != null,
                "delete is never live: the engine has no delete, and it says why");
        check(Commands.reason("profiler", working) != null,
                "the profiler is never live: the engine reports no frames, and it says why");
        check("لا شيء على الأرض".equals(Commands.reason("hierarchy", empty)),
                "the hierarchy with an empty floor says so");
        check(Commands.reason("hierarchy", working) == null, "the hierarchy with pieces is live");
        check(Commands.reason("hub", empty) == null, "the home screen is always live");
        check(Commands.reason("settings", empty) == null, "settings are always live");

        boolean everyRowAnswered = true;
        for (Commands.Item item : items) {
            String reason = Commands.reason(item.id, empty);
            if (reason != null && reason.trim().isEmpty()) everyRowAnswered = false;
            if (reason != null && "ok".equalsIgnoreCase(reason.trim())) everyRowAnswered = false;
        }
        check(everyRowAnswered, "no dead row carries an empty reason or the word ok");

        // The console keeps what it was given and drops the oldest when it is full.
        Console.clear();
        check(Console.size() == 0, "the console starts empty");
        Console.log("أمر: save");
        Console.log(null);
        Console.log("   ");
        check(Console.size() == 1, "blank lines are not log lines");
        for (int i = 0; i < 250; ++i) Console.log("line " + i);
        check(Console.size() == 200, "the console keeps the last two hundred lines");
        check(Console.lines().get(Console.size() - 1).endsWith("line 249"),
                "the newest line is the last one");
        Console.clear();
        check(Console.size() == 0, "clearing empties it");

        System.out.println();
        if (failures == 0) {
            System.out.println("all command tests passed (" + checks + " checks)");
        } else {
            System.out.println(failures + " command test(s) failed of " + checks);
            System.exit(1);
        }
    }
}
