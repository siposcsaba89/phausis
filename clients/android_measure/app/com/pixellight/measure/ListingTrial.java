package com.pixellight.measure;

import android.content.ContentResolver;
import android.database.Cursor;
import android.net.Uri;
import android.os.Environment;
import android.os.ParcelFileDescriptor;
import android.provider.DocumentsContract;
import android.provider.DocumentsContract.Document;
import android.system.ErrnoException;
import android.system.Os;
import android.system.StructStat;
import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Set;
import java.util.concurrent.ExecutionException;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;
import java.util.function.Consumer;

/** Compares the ways to list one folder. It only reads. */
class ListingTrial {
    private static final int ROUNDS = 5;
    private static final int AT_ONCE = 4;
    private static final String[] WITHOUT_FLAGS = {Document.COLUMN_DOCUMENT_ID, Document.COLUMN_DISPLAY_NAME, Document.COLUMN_MIME_TYPE,
        Document.COLUMN_SIZE, Document.COLUMN_LAST_MODIFIED};

    private final ContentResolver resolver;
    private final Uri tree;
    private final String folder;
    private final Consumer<String> report;

    private interface Way {
        int run() throws IOException;
    }

    ListingTrial(ContentResolver resolver, Uri tree, String folder, Consumer<String> report) {
        this.resolver = resolver;
        this.tree = tree;
        this.folder = folder;
        this.report = report;
    }

    void run() throws IOException {
        Uri children = DocumentsContract.buildChildDocumentsUriUsingTree(tree, folder);
        Uri self = DocumentsContract.buildDocumentUriUsingTree(tree, folder);
        List<FolderReader.Entry> entries = FolderReader.list(resolver, tree, folder);
        time("Mostani mód, hat oszlop", () -> FolderReader.list(resolver, tree, folder).size());
        time("Jelzők (flags) nélkül", () -> count(children, WITHOUT_FLAGS));
        time("Csak azonosító", () -> count(children, new String[] {Document.COLUMN_DOCUMENT_ID}));
        time(AT_ONCE + " lekérdezés egyszerre, összesen", () -> countAtOnce(children));
        time("Csak a mappa ideje", () -> count(self, WITHOUT_FLAGS));
        if (!FolderReader.STORAGE.equals(tree.getAuthority()))
            return;
        if (Environment.isExternalStorageManager())
            report.accept("A minden fájlhoz való hozzáférés be van kapcsolva, ezért a következő két sor nem mutatja, mi megy nélküle");
        File path = FolderReader.path(folder);
        time("Útvonalas lista", () -> {
            String[] names = path.list();
            return names == null ? -1 : names.length;
        });
        time("Ismert nevek mérete és ideje útvonallal, ennyi egyezik", () -> matching(path, entries));
        if (entries.stream().anyMatch(entry -> entry.folder))
            report.accept("Mappaleíró: kihagyva, mert almappák is vannak, és az Android mindet átnézné");
        else
            readDescriptor(self, entries);
    }

    /** Milliseconds since 1970 as the provider and as the path tell it, -1 for unknown. */
    long[] folderTimes() {
        long provider = -1;
        try (Cursor row = resolver.query(DocumentsContract.buildDocumentUriUsingTree(tree, folder), new String[] {Document.COLUMN_LAST_MODIFIED}, null, null, null)) {
            if (row != null && row.moveToFirst() && !row.isNull(0))
                provider = row.getLong(0);
        }
        try {
            return new long[] {provider, changed(Os.stat(FolderReader.path(folder).getPath()))};
        } catch (ErrnoException e) {
            return new long[] {provider, -1};
        }
    }

    private void readDescriptor(Uri self, List<FolderReader.Entry> entries) {
        long start = System.nanoTime();
        try (ParcelFileDescriptor file = resolver.openFileDescriptor(self, "r")) {
            report.accept(String.format(FolderPage.HUNGARIAN, "Mappaleíró megnyitása: %.1f ms", (System.nanoTime() - start) / 1e6));
            Set<String> expected = new HashSet<>();
            for (FolderReader.Entry entry : entries)
                expected.add(entry.name);
            time("Nevek a nyitott mappaleíróból, ennyi egyezik", () -> {
                byte[][] names = FolderReader.names(file.getFd());
                int same = 0;
                for (byte[] name : names == null ? new byte[0][] : names)
                    same += expected.contains(new String(name, StandardCharsets.UTF_8)) ? 1 : 0;
                return names == null ? -1 : same;
            });
        } catch (IOException | RuntimeException e) {
            report.accept("Mappaleíró: nem megy (" + e.getClass().getSimpleName() + ")");
        }
    }

    private static int matching(File path, List<FolderReader.Entry> entries) {
        int same = 0;
        for (FolderReader.Entry entry : entries) {
            try {
                StructStat now = Os.stat(path + "/" + entry.name);
                same += entry.folder || now.st_size == entry.size && changed(now) / 1000 == entry.changed / 1000 ? 1 : 0;
            } catch (ErrnoException e) {
                continue;
            }
        }
        return same;
    }

    private static long changed(StructStat file) {
        return file.st_mtim.tv_sec * 1000 + file.st_mtim.tv_nsec / 1000000;
    }

    private int count(Uri uri, String[] columns) throws IOException {
        try (Cursor rows = resolver.query(uri, columns, null, null, null)) {
            if (rows == null)
                throw new IOException();
            int count = 0;
            for (; rows.moveToNext(); ++count)
                for (int i = 0; i < columns.length; ++i)
                    rows.getString(i);
            return count;
        }
    }

    private int countAtOnce(Uri children) throws IOException {
        ExecutorService threads = Executors.newFixedThreadPool(AT_ONCE);
        try {
            List<Future<Integer>> counts = new ArrayList<>();
            for (int i = 0; i < AT_ONCE; ++i)
                counts.add(threads.submit(() -> count(children, WITHOUT_FLAGS)));
            int all = 0;
            for (Future<Integer> count : counts)
                all += count.get();
            return all;
        } catch (ExecutionException | InterruptedException e) {
            throw new IOException(e);
        } finally {
            threads.shutdown();
        }
    }

    private void time(String name, Way way) throws IOException {
        List<Double> times = new ArrayList<>();
        int count = 0;
        for (int i = 0; i < ROUNDS; ++i) {
            long start = System.nanoTime();
            count = way.run();
            times.add((System.nanoTime() - start) / 1e6);
        }
        report.accept(String.format(FolderPage.HUNGARIAN, "%s: %d elem, először %.1f ms, középérték %.1f ms", name, count, times.get(0), FolderPage.median(times)));
    }
}
