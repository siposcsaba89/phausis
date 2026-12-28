package com.pixellight.measure;

import android.content.ContentProviderClient;
import android.content.Context;
import android.net.Uri;
import android.os.Bundle;
import android.os.DeadObjectException;
import android.os.RemoteException;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.function.Consumer;
import java.util.zip.CRC32;

/** What the system does when a name exists, and whether a save that is cut off anywhere leaves a complete file. */
class SavingTrial {
    private static final TestFolder.Steps ALL = step -> {};
    private static final String FRESH = ".uj";
    private static final String OLD = ".regi";
    private static final String[] STOPS = {"az új fájl fele kész", "az új fájl kész, de nincs kiírva", "az új fájl kiírva", "a régi félretéve",
        "az új a helyén", "a félretett törölve"};

    private final Context context;
    private final Uri tree;
    private final TestFolder folder;
    private final Consumer<String> report;

    SavingTrial(Context context, Uri tree, Consumer<String> report) throws IOException {
        this.context = context;
        this.tree = tree;
        this.report = report;
        folder = TestFolder.open(context.getContentResolver(), tree, TestFolder.mark(context), true);
    }

    static void save(TestFolder folder, String name, byte[] content, TestFolder.Steps steps) throws IOException {
        expect(folder.create(name + FRESH, content, steps), name + FRESH);
        boolean replaces = folder.has(name);
        if (replaces) {
            expect(folder.rename(name, name + OLD), name + OLD);
            steps.reached(4);
        }
        expect(folder.rename(name + FRESH, name), name);
        steps.reached(5);
        if (replaces)
            folder.delete(name + OLD);
        steps.reached(6);
    }

    static void repair(TestFolder folder, String name) throws IOException {
        boolean fresh = folder.has(name + FRESH);
        boolean old = folder.has(name + OLD);
        if (!folder.has(name)) {
            if (fresh && version(folder.read(name + FRESH)) > 0) {
                expect(folder.rename(name + FRESH, name), name);
                fresh = false;
            } else if (old) {
                expect(folder.rename(name + OLD, name), name);
                old = false;
            }
        }
        if (fresh)
            folder.delete(name + FRESH);
        if (old)
            folder.delete(name + OLD);
    }

    private static void expect(String name, String wanted) throws IOException {
        if (!name.equals(wanted))
            throw new IOException();
    }

    private static byte[] content(int version) {
        byte[] bytes = new byte[20000];
        Arrays.fill(bytes, (byte) version);
        CRC32 sum = new CRC32();
        sum.update(bytes, 0, bytes.length - 4);
        ByteBuffer.wrap(bytes).putInt(bytes.length - 4, (int) sum.getValue());
        return bytes;
    }

    /** 0 when the file is not complete. */
    private static int version(byte[] bytes) {
        if (bytes.length < 5)
            return 0;
        CRC32 sum = new CRC32();
        sum.update(bytes, 0, bytes.length - 4);
        return ByteBuffer.wrap(bytes).getInt(bytes.length - 4) == (int) sum.getValue() ? bytes[0] : 0;
    }

    void run() throws IOException, RemoteException {
        String name = folder.named("proba.xmp");
        String other = folder.named("masik.xmp");
        clear();

        folder.create(name, content(1), ALL);
        attempt("Létrehozás létező névvel", () -> folder.create(name, content(2), ALL));
        report.accept("   utána: " + state(folder));
        clear();

        folder.create(name, content(1), ALL);
        folder.create(other, content(2), ALL);
        attempt("Átnevezés létező névre", () -> folder.rename(other, name));
        report.accept("   utána: " + state(folder));
        clear();

        TestFolder inner = folder.subfolder(folder.named("almappa"), true);
        inner.create(name, content(1), ALL);
        folder.create(name, content(2), ALL);
        attempt("Áthelyezés olyan mappába, ahol van ilyen név", () -> folder.moveTo(inner, name));
        report.accept("   utána itt: " + state(folder) + "; ott: " + state(inner));
        inner.remove();
        clear();

        folder.create(name, content(1), ALL);
        long[] emptied = {-1};
        attempt("Felülírás helyben (\"rwt\")", () -> {
            folder.overwrite(name, content(2), step -> emptied[0] = sizeOf(name));
            return name;
        });
        report.accept("   megnyitás után, írás előtt: " + emptied[0] + " bájt; utána: " + state(folder));
        clear();

        measure(name);
        for (int stop = 1; stop <= STOPS.length; ++stop)
            cutOff(name, true, stop);
        for (int stop : new int[] {1, 2, 3, 5})
            cutOff(name, false, stop);

        folder.create(name, content(1), ALL);
        boolean died = saveElsewhere("overwrite", name, 1);
        report.accept("Kilövés \"rwt\" közben" + (died ? "" : " (NEM SIKERÜLT KILŐNI)") + ": " + state(folder));
        clear();
    }

    private void measure(String name) throws IOException {
        List<Double> creating = new ArrayList<>();
        List<Double> writing = new ArrayList<>();
        List<Double> renaming = new ArrayList<>();
        List<Double> deleting = new ArrayList<>();
        List<Double> all = new ArrayList<>();
        save(folder, name, content(1), ALL);
        for (int i = 0; i < 20; ++i) {
            long start = System.nanoTime();
            save(folder, name, content(1 + i % 2), ALL);
            all.add((System.nanoTime() - start) / 1e6);
            creating.add(folder.creating);
            writing.add(folder.writing);
            renaming.add(folder.renaming);
            deleting.add(folder.deleting);
        }
        report.accept(String.format(FolderPage.HUNGARIAN, "Biztonságos mentés 20-szor, a fájlok keresésével: középérték %.1f ms, leghosszabb %.1f ms. "
            + "Ebből létrehozás %.1f, írás és kiírás %.1f, a két átnevezés egyenként %.1f, törlés %.1f ms",
            FolderPage.median(all), java.util.Collections.max(all), FolderPage.median(creating), FolderPage.median(writing), FolderPage.median(renaming),
            FolderPage.median(deleting)));
        clear();
    }

    private void cutOff(String name, boolean replaces, int stop) throws IOException, RemoteException {
        if (replaces)
            save(folder, name, content(1), ALL);
        boolean died = saveElsewhere("save", name, stop);
        String before = state(folder);
        boolean whole = before.contains("egész");
        repair(folder, name);
        List<FolderReader.Entry> left = folder.files();
        left.removeIf(entry -> entry.folder);
        boolean nothing = !replaces && stop == 1 && left.isEmpty();
        boolean good = died && (nothing || left.size() == 1 && left.get(0).name.equals(name) && version(folder.read(name)) > 0) && (whole || !replaces);
        report.accept((good ? "JÓ" : "HIBA") + (died ? "" : " (nem sikerült kilőni)") + " – " + (replaces ? "mentés" : "első mentés") + " kilőve, amikor "
            + STOPS[stop - 1] + ": " + before + " → javítás után: " + state(folder));
        clear();
    }

    /** True when the other process has died in it. */
    private boolean saveElsewhere(String method, String name, int last) throws IOException, RemoteException {
        Bundle values = new Bundle();
        values.putString("tree", tree.toString());
        values.putString("mark", TestFolder.mark(context));
        values.putByteArray("content", content(2));
        values.putInt("last", last);
        try (ContentProviderClient saver = context.getContentResolver().acquireUnstableContentProviderClient("com.pixellight.app.saver")) {
            saver.call(method, name, values);
            return false;
        } catch (DeadObjectException e) {
            return true;
        }
    }

    private interface Attempt {
        String run() throws IOException;
    }

    private void attempt(String what, Attempt attempt) {
        try {
            report.accept(what + ": elfogadta, a kapott név: " + folder.shortName(attempt.run()));
        } catch (IOException | RuntimeException e) {
            report.accept(what + ": elutasította (" + e.getClass().getSimpleName() + ")");
        }
    }

    private long sizeOf(String name) {
        try {
            return folder.read(name).length;
        } catch (IOException e) {
            return -1;
        }
    }

    private String state(TestFolder place) throws IOException {
        List<String> files = new ArrayList<>();
        for (FolderReader.Entry entry : place.files()) {
            if (entry.folder)
                continue;
            byte[] bytes = place.read(entry.name);
            String state = switch (version(bytes)) {
                case 1 -> "régi, egész";
                case 2 -> "új, egész";
                default -> "HIÁNYOS, " + bytes.length + " bájt";
            };
            files.add(place.shortName(entry.name) + " (" + state + ")");
        }
        java.util.Collections.sort(files);
        return files.isEmpty() ? "nincs fájl" : String.join(", ", files);
    }

    private void clear() throws IOException {
        for (FolderReader.Entry entry : folder.files())
            if (!entry.folder)
                folder.delete(entry.name);
    }
}
