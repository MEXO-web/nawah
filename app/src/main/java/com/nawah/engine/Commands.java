package com.nawah.engine;

import java.util.ArrayList;
import java.util.List;

// The editor's command table, with no Android in it.
//
// Every row a person can see in the phone's menu is one of these, and every one
// of them either does something or carries the reason it cannot. The reason is
// decided here, from the state the editor is actually in, so the menu cannot show
// a live button that does nothing or a dead one with no explanation. The engine
// has no delete and no per-piece selection by index yet; those rows say so
// instead of disappearing.
//
// Pure Java on purpose: the tests call this directly, with no device and no GL.
public final class Commands {

    public static final String GROUP_PROJECT = "المشروع";
    public static final String GROUP_EDIT = "التحرير";
    public static final String GROUP_VIEW = "العرض";
    public static final String GROUP_TOOLS = "الأدوات";

    public static final class Item {
        public final String id;
        public final String label;
        public final String group;

        public Item(String id, String label, String group) {
            this.id = id;
            this.label = label;
            this.group = group;
        }
    }

    // The state a reason is decided from. One object, filled from the activity.
    public static final class State {
        public boolean hasSelection;
        public int pieces;
        public int savedStreets;
        public String streetName = "";

        public State(boolean hasSelection, int pieces, int savedStreets, String streetName) {
            this.hasSelection = hasSelection;
            this.pieces = pieces;
            this.savedStreets = savedStreets;
            this.streetName = streetName == null ? "" : streetName;
        }
    }

    private Commands() {
    }

    public static List<Item> all() {
        List<Item> items = new ArrayList<Item>();
        items.add(new Item("new", "شارع جديد", GROUP_PROJECT));
        items.add(new Item("open", "افتح شارعاً", GROUP_PROJECT));
        items.add(new Item("save", "احفظ الشارع", GROUP_PROJECT));
        items.add(new Item("rename", "اسم الشارع", GROUP_PROJECT));
        items.add(new Item("store", "المتجر", GROUP_PROJECT));

        items.add(new Item("place", "ضع قطعة", GROUP_EDIT));
        items.add(new Item("nudge", "حرّك القطعة", GROUP_EDIT));
        items.add(new Item("turn", "دوّر القطعة", GROUP_EDIT));
        items.add(new Item("snap", "محاذاة القطعة", GROUP_EDIT));
        items.add(new Item("delete", "احذف القطعة", GROUP_EDIT));
        items.add(new Item("clear", "أفرغ الأرض", GROUP_EDIT));

        items.add(new Item("hub", "الشاشة الرئيسية", GROUP_VIEW));
        items.add(new Item("hierarchy", "التسلسل", GROUP_VIEW));
        items.add(new Item("inspector", "المفتش", GROUP_VIEW));

        items.add(new Item("explorer", "مستكشف الشوارع", GROUP_TOOLS));
        items.add(new Item("console", "الطرفية", GROUP_TOOLS));
        items.add(new Item("profiler", "الأداء", GROUP_TOOLS));
        items.add(new Item("settings", "إعدادات", GROUP_TOOLS));
        return items;
    }

    // Null when the command can run; the sentence a person reads when it cannot.
    public static String reason(String id, State state) {
        if ("save".equals(id)) {
            return state.streetName.trim().isEmpty() ? "اكتب اسماً للشارع أولاً" : null;
        }
        if ("open".equals(id) || "explorer".equals(id)) {
            return state.savedStreets > 0 ? null : "لا توجد شوارع محفوظة بعد";
        }
        if ("nudge".equals(id) || "turn".equals(id) || "snap".equals(id)) {
            return state.hasSelection ? null : "اختر قطعة أولاً";
        }
        if ("delete".equals(id)) {
            return "المحرك لا يملك حذف قطعة بعد";
        }
        if ("clear".equals(id)) {
            return state.pieces > 0 ? null : "الأرض فارغة بالفعل";
        }
        if ("inspector".equals(id)) {
            return state.pieces > 0 ? null : "لا شيء على الأرض لوصفه";
        }
        if ("hierarchy".equals(id)) {
            return state.pieces > 0 ? null : "لا شيء على الأرض";
        }
        if ("profiler".equals(id)) {
            return "المحرك لا يبلّغ عن الإطارات بعد";
        }
        return null;
    }

    public static boolean enabled(String id, State state) {
        return reason(id, state) == null;
    }
}
