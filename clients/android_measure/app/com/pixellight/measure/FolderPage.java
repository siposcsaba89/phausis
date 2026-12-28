package com.pixellight.measure;

import android.app.Activity;
import android.content.ContentResolver;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.UriPermission;
import android.graphics.Insets;
import android.net.Uri;
import android.os.Build;
import android.os.Environment;
import android.os.ParcelFileDescriptor;
import android.os.RemoteException;
import android.provider.DocumentsContract;
import android.view.View;
import android.view.WindowInsets;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardOpenOption;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Date;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;

/** The page for trying picked folders with a finger. Its results never name a file or folder of the user. */
class FolderPage {
    static final Locale HUNGARIAN = new Locale("hu");
    private static final int PICK = 1;
    private static final int PHOTOS = 1000;
    private static final int MOST_FILES = 20000;

    private final Activity activity;
    private final ContentResolver resolver;
    private final File results;
    private final TextView place;
    private final TextView status;
    private final TextView text;
    private final List<Button> buttons = new ArrayList<>();
    private Uri tree;

    private interface Task {
        void run() throws IOException, RemoteException;
    }

    FolderPage(Activity activity) {
        this.activity = activity;
        resolver = activity.getContentResolver();
        results = new File(activity.getFilesDir(), "folder_trial.txt");
        LinearLayout column = new LinearLayout(activity);
        column.setOrientation(LinearLayout.VERTICAL);
        place = addText(column, 20);
        addButton(column, "1. Mappa kiválasztása", this::pick);
        addButton(column, "2. Fájlok listázása", () -> start(this::list));
        addButton(column, "3. Legnagyobb nyers kép olvasása", () -> start(this::readLargest));
        addButton(column, "4. 1000 próbafájl készítése és listázása", () -> start(this::makePhotos));
        addButton(column, "5. Biztonságos mentés próbája", () -> start(this::trySaving));
        addButton(column, "6. Próbamappa törlése", () -> start(this::remove));
        addButton(column, "7. Listázási módok összehasonlítása", () -> start(this::compareListing));
        status = addText(column, 20);
        text = addText(column, 16);
        text.setTextIsSelectable(true);
        ScrollView page = new ScrollView(activity);
        page.addView(column);
        page.setOnApplyWindowInsetsListener((view, insets) -> {
            Insets bars = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
            view.setPadding(bars.left + 40, bars.top + 20, bars.right + 40, bars.bottom + 20);
            return WindowInsets.CONSUMED;
        });
        activity.setContentView(page);

        String saved = settings().getString("tree", null);
        tree = saved == null ? null : Uri.parse(saved);
        start(this::checkPermissions);
    }

    private TextView addText(LinearLayout column, int size) {
        TextView view = new TextView(activity);
        view.setTextSize(size);
        view.setPadding(10, 20, 10, 20);
        column.addView(view);
        return view;
    }

    private void addButton(LinearLayout column, String title, Runnable action) {
        Button button = new Button(activity);
        button.setText(title);
        button.setTextSize(20);
        button.setAllCaps(false);
        button.setMinHeight((int) (64 * activity.getResources().getDisplayMetrics().density));
        button.setOnClickListener(view -> action.run());
        column.addView(button);
        buttons.add(button);
    }

    private SharedPreferences settings() {
        return activity.getSharedPreferences("folder_trial", Activity.MODE_PRIVATE);
    }

    private void pick() {
        activity.startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), PICK);
    }

    void picked(int request, int result, Intent data) {
        if (request != PICK || result != Activity.RESULT_OK || data == null || data.getData() == null)
            return;
        Uri chosen = data.getData();
        start(() -> {
            resolver.takePersistableUriPermission(chosen, data.getFlags() & (Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION));
            tree = chosen;
            settings().edit().putString("tree", chosen.toString()).commit();
            heading("Új mappa kiválasztva");
        });
    }

    private void start(Task task) {
        for (Button button : buttons)
            button.setEnabled(false);
        status.setText("Dolgozom…");
        text.setText("");
        new Thread(() -> {
            try {
                task.run();
            } catch (IOException | RemoteException | RuntimeException e) {
                android.util.Log.e("PixelLight", "The trial of folders failed", e);
                report("Nem sikerült: " + e.getClass().getSimpleName());
            }
            activity.runOnUiThread(this::showState);
        }).start();
    }

    private void showState() {
        boolean writable = tree != null && TestFolder.allowedIn(tree);
        for (int i = 0; i < buttons.size(); ++i)
            buttons.get(i).setEnabled(i == 0 || i == 5 || tree != null && (i < 3 || i == 6 || writable));
        place.setText(tree == null ? "Még nincs mappa kiválasztva." : "A kiválasztott mappa helye: " + FolderReader.kind(activity, tree)
            + (writable ? "" : ". Itt csak listázni és olvasni lehet, írni nem."));
        status.setText("Kész.");
        try {
            List<String> newestFirst = new ArrayList<>(List.of((results.exists() ? new String(Files.readAllBytes(results.toPath()), StandardCharsets.UTF_8) : "").strip().split("\n\n")));
            Collections.reverse(newestFirst);
            text.setText(String.join("\n\n", newestFirst));
        } catch (IOException e) {
            status.setText("Az eredmények nem olvashatók.");
        }
    }

    private void report(String line) {
        try {
            Files.write(results.toPath(), (line + "\n").getBytes(StandardCharsets.UTF_8), StandardOpenOption.CREATE, StandardOpenOption.APPEND);
        } catch (IOException e) {
            activity.runOnUiThread(() -> status.setText("Az eredmény nem menthető."));
        }
        activity.runOnUiThread(() -> text.append(line + "\n"));
    }

    private void report(String format, Object... values) {
        report(String.format(HUNGARIAN, format, values));
    }

    private void heading(String title) {
        report("\n" + new SimpleDateFormat("yyyy-MM-dd HH:mm", HUNGARIAN).format(new Date()) + " – " + title + " – "
            + (tree == null ? "nincs mappa" : FolderReader.kind(activity, tree)) + ", Android " + Build.VERSION.RELEASE + ", hozzáférés minden fájlhoz: "
            + (Environment.isExternalStorageManager() ? "van" : "nincs"));
    }

    private void checkPermissions() throws IOException {
        List<UriPermission> kept = resolver.getPersistedUriPermissions();
        if (kept.isEmpty())
            return;
        heading("Az oldal megnyitása");
        for (UriPermission permission : kept) {
            Uri folder = permission.getUri();
            String state;
            try {
                state = "olvasható, " + FolderReader.list(resolver, folder, DocumentsContract.getTreeDocumentId(folder)).size() + " elem";
            } catch (IOException | RuntimeException e) {
                state = "most nem olvasható (" + e.getClass().getSimpleName() + ")";
            }
            report("Megmaradt engedély: " + FolderReader.kind(activity, folder) + ", " + (permission.isWritePermission() ? "írható, " : "") + state);
        }
    }

    private void list() throws IOException {
        heading("Listázás");
        timeLists(DocumentsContract.getTreeDocumentId(tree));
        List<FolderReader.Entry> files = new ArrayList<>();
        long start = System.nanoTime();
        int folders = collect(files);
        report("Almappákkal együtt: %d fájl%s, %d mappa, %.0f ms", files.size(), files.size() >= MOST_FILES ? " (itt megálltam)" : "", folders, since(start));
    }

    private void timeLists(String folder) throws IOException {
        for (String round : new String[] {"Első", "Második"}) {
            long start = System.nanoTime();
            List<FolderReader.Entry> entries = FolderReader.list(resolver, tree, folder);
            double time = since(start);
            int folders = 0;
            int raw = 0;
            for (FolderReader.Entry entry : entries) {
                folders += entry.folder ? 1 : 0;
                raw += entry.isRaw() ? 1 : 0;
            }
            report("%s listázás: %d fájl, ebből %d nyers kép, és %d mappa, %.0f ms", round, entries.size() - folders, raw, folders, time);
        }
        if (!Environment.isExternalStorageManager() || !FolderReader.STORAGE.equals(tree.getAuthority()))
            return;
        long start = System.nanoTime();
        File[] entries = FolderReader.path(folder).listFiles();
        for (File entry : entries == null ? new File[0] : entries)
            Files.readAttributes(entry.toPath(), java.nio.file.attribute.BasicFileAttributes.class);
        report("Ugyanez közvetlen úton: %d elem, %.0f ms", entries == null ? -1 : entries.length, since(start));
    }

    private void compareListing() throws IOException {
        heading("Listázási módok: a kiválasztott mappa");
        new ListingTrial(resolver, tree, DocumentsContract.getTreeDocumentId(tree), this::report).run();
        TestFolder own = TestFolder.allowedIn(tree) ? TestFolder.open(resolver, tree, TestFolder.mark(activity), false) : null;
        TestFolder photos = own == null ? null : own.subfolder(own.named("sok"), false);
        if (photos == null) {
            report("Az 1000 próbafájl nincs meg. Ha azzal is mérnéd, előbb a 4. gomb kell");
            return;
        }
        heading("Listázási módok: az 1000 próbafájl");
        ListingTrial trial = new ListingTrial(resolver, tree, photos.document(), this::report);
        trial.run();
        long[] before = trial.folderTimes();
        android.os.SystemClock.sleep(2100);
        String name = photos.named("valtozas.xmp");
        photos.create(name, new byte[16], step -> {});
        long[] after = trial.folderTimes();
        photos.delete(name);
        report("Új fájl után a mappa ideje változott-e: lekérdezve %s, útvonallal %s", before[0] != after[0] ? "igen" : "nem", before[1] != after[1] ? "igen" : "nem");
    }

    private int collect(List<FolderReader.Entry> files) throws IOException {
        List<String> folders = new ArrayList<>(List.of(DocumentsContract.getTreeDocumentId(tree)));
        for (int i = 0; i < folders.size() && files.size() < MOST_FILES; ++i)
            for (FolderReader.Entry entry : FolderReader.list(resolver, tree, folders.get(i))) {
                if (entry.folder)
                    folders.add(entry.id);
                else
                    files.add(entry);
            }
        return folders.size() - 1;
    }

    private void readLargest() throws IOException {
        heading("Olvasás");
        List<FolderReader.Entry> files = new ArrayList<>();
        collect(files);
        if (files.stream().anyMatch(FolderReader.Entry::isRaw))
            files.removeIf(file -> !file.isRaw());
        else
            report("Nincs nyers kép, ezért a legnagyobb fájlt olvasom");
        files.sort((a, b) -> Long.compare(b.size, a.size));
        if (files.isEmpty()) {
            report("Nincs fájl a mappában");
            return;
        }
        boolean direct = Environment.isExternalStorageManager() && FolderReader.STORAGE.equals(tree.getAuthority());
        report("Először, leíróval", List.of(readDescriptor(files.get(0), false)));
        if (direct && files.size() > 1)
            report("Először, közvetlen úton (a második legnagyobb)", List.of(FolderReader.read(FolderReader.path(files.get(1).id).getPath(), -1)));
        List<long[]> stream = new ArrayList<>();
        List<long[]> descriptor = new ArrayList<>();
        List<long[]> again = new ArrayList<>();
        List<long[]> path = new ArrayList<>();
        for (int i = 0; i < 3; ++i) {
            stream.add(readStream(files.get(0)));
            descriptor.add(readDescriptor(files.get(0), false));
            again.add(readDescriptor(files.get(0), true));
            if (direct)
                path.add(FolderReader.read(FolderReader.path(files.get(0).id).getPath(), -1));
        }
        report("Ismételve, Java-folyammal", stream);
        report("Ismételve, leíróval (pread)", descriptor);
        report("Ismételve, /proc/self/fd úton", again);
        if (direct)
            report("Ismételve, közvetlen úton", path);
    }

    private void report(String way, List<long[]> times) {
        if (times.stream().anyMatch(time -> time.length < 4)) {
            report("%s: nem megy (hibakód %d)", way, times.stream().filter(time -> time.length < 4).findFirst().get()[0]);
            return;
        }
        double[] middle = new double[3];
        for (int i = 0; i < 3; ++i) {
            int part = i;
            middle[i] = median(times.stream().map(time -> time[part] / 1e6).collect(java.util.stream.Collectors.toList()));
        }
        double size = times.get(0)[3] / 1048576.0;
        report("%s: %.1f MB, megnyitás %.1f ms, első MB %.1f ms, egész %.0f ms (%.0f MB/s)", way, size, middle[0], middle[1], middle[2], size * 1000 / middle[2]);
    }

    private long[] readDescriptor(FolderReader.Entry entry, boolean asPath) throws IOException {
        long start = System.nanoTime();
        try (ParcelFileDescriptor file = resolver.openFileDescriptor(DocumentsContract.buildDocumentUriUsingTree(tree, entry.id), "r")) {
            long opened = System.nanoTime() - start;
            long[] times = asPath ? FolderReader.read("/proc/self/fd/" + file.getFd(), -1) : FolderReader.read(null, file.getFd());
            if (times.length == 4)
                times[0] += opened;
            return times;
        }
    }

    private long[] readStream(FolderReader.Entry entry) throws IOException {
        byte[] buffer = new byte[1 << 20];
        long start = System.nanoTime();
        try (InputStream from = resolver.openInputStream(DocumentsContract.buildDocumentUriUsingTree(tree, entry.id))) {
            long opened = System.nanoTime();
            long bytes = 0;
            for (int count = 0; count >= 0 && bytes < buffer.length; count = from.read(buffer, (int) bytes, buffer.length - (int) bytes))
                bytes += count;
            long first = System.nanoTime();
            for (int count = 0; count >= 0; count = from.read(buffer))
                bytes += count;
            return new long[] {opened - start, first - opened, System.nanoTime() - opened, bytes};
        }
    }

    private void makePhotos() throws IOException {
        heading("1000 próbafájl");
        TestFolder own = TestFolder.open(resolver, tree, TestFolder.mark(activity), true);
        TestFolder photos = own.subfolder(own.named("sok"), true);
        Set<String> present = new HashSet<>();
        for (FolderReader.Entry entry : photos.files())
            present.add(entry.name);
        int made = 0;
        byte[] content = new byte[1024];
        long start = System.nanoTime();
        for (int i = 0; i < PHOTOS; ++i) {
            String name = photos.named(String.format(Locale.ROOT, "%04d.arw", i));
            if (present.contains(name))
                continue;
            photos.create(name, content, step -> {});
            ++made;
            if (i % 50 == 0) {
                String progress = "Dolgozom… " + i + " / " + PHOTOS;
                activity.runOnUiThread(() -> status.setText(progress));
            }
        }
        if (made > 0)
            report("%d apró fájl készítése: %.0f ms, egy fájl %.1f ms", made, since(start), since(start) / made);
        timeLists(photos.document());
    }

    private void trySaving() throws IOException, RemoteException {
        heading("Biztonságos mentés");
        new SavingTrial(activity, tree, this::report).run();
    }

    private void remove() throws IOException {
        heading("Próbamappák törlése");
        for (UriPermission permission : resolver.getPersistedUriPermissions()) {
            if (!permission.isWritePermission() || !TestFolder.allowedIn(permission.getUri()))
                continue;
            String kind = FolderReader.kind(activity, permission.getUri());
            try {
                TestFolder own = TestFolder.open(resolver, permission.getUri(), TestFolder.mark(activity), false);
                int others = own == null ? 0 : own.remove();
                report(kind + ": " + (own == null ? "nincs próbamappa" : others == 0 ? "a próbamappa törölve" : "a próbamappa maradt, mert idegen fájl van benne: " + others));
            } catch (IOException | RuntimeException e) {
                report(kind + ": nem sikerült (" + e.getClass().getSimpleName() + ")");
            }
        }
    }

    private static double since(long start) {
        return (System.nanoTime() - start) / 1e6;
    }

    static double median(List<Double> values) {
        List<Double> sorted = new ArrayList<>(values);
        Collections.sort(sorted);
        return sorted.get(sorted.size() / 2);
    }
}
