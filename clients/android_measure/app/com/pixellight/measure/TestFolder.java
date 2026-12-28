package com.pixellight.measure;

import android.content.ContentResolver;
import android.content.Context;
import android.content.SharedPreferences;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.provider.DocumentsContract;
import android.provider.DocumentsContract.Document;
import java.io.FileNotFoundException;
import java.io.FileOutputStream;
import java.io.IOException;
import java.util.ArrayList;
import java.util.List;
import java.util.UUID;

/**
 * The only code of the trial that writes, renames or deletes. It takes names, never documents: a name must begin with the secret mark of this
 * installation, and it is looked up in the page's own folder, whose name ends with the same mark.
 */
class TestFolder {
    interface Steps {
        void reached(int step);
    }

    private final ContentResolver resolver;
    private final Uri tree;
    private final String mark;
    private final String folder;

    /** Milliseconds in the calls alone, without the search for the file. */
    double creating;
    double writing;
    double renaming;
    double deleting;

    private TestFolder(ContentResolver resolver, Uri tree, String mark, String folder) {
        this.resolver = resolver;
        this.tree = tree;
        this.mark = mark;
        this.folder = folder;
    }

    static synchronized String mark(Context context) throws IOException {
        SharedPreferences settings = context.getSharedPreferences("folder_trial", Context.MODE_PRIVATE);
        String mark = settings.getString("mark", null);
        if (mark == null) {
            mark = UUID.randomUUID().toString().substring(0, 8);
            if (!settings.edit().putString("mark", mark).commit())
                throw new IOException();
        }
        return mark;
    }

    static boolean allowedIn(Uri tree) {
        if (!FolderReader.STORAGE.equals(tree.getAuthority()))
            return false;
        for (String part : DocumentsContract.getTreeDocumentId(tree).split("[:/]"))
            if (part.equalsIgnoreCase("DCIM"))
                return false;
        return true;
    }

    /** Null when it is not there and not to be made. */
    static TestFolder open(ContentResolver resolver, Uri tree, String mark, boolean make) throws IOException {
        if (!allowedIn(tree) || mark.length() != 8)
            throw new SecurityException();
        String root = DocumentsContract.getTreeDocumentId(tree);
        String name = "PixelLight-proba-" + mark;
        return inside(new TestFolder(resolver, tree, mark, root), root, name, make);
    }

    TestFolder subfolder(String name, boolean make) throws IOException {
        return inside(this, folder, checked(name), make);
    }

    private static TestFolder inside(TestFolder from, String parent, String name, boolean make) throws IOException {
        for (FolderReader.Entry entry : FolderReader.list(from.resolver, from.tree, parent))
            if (entry.name.equals(name) && entry.folder)
                return new TestFolder(from.resolver, from.tree, from.mark, entry.id);
        if (!make)
            return null;
        Uri made = DocumentsContract.createDocument(from.resolver, from.uri(parent), Document.MIME_TYPE_DIR, name);
        if (made == null || !name.equals(from.nameOf(made)))
            throw new IOException();
        return new TestFolder(from.resolver, from.tree, from.mark, DocumentsContract.getDocumentId(made));
    }

    String named(String name) {
        return "pl-" + mark + "-" + name;
    }

    String shortName(String name) {
        return name.replace(named(""), "");
    }

    String document() {
        return folder;
    }

    List<FolderReader.Entry> files() throws IOException {
        List<FolderReader.Entry> own = new ArrayList<>();
        for (FolderReader.Entry entry : FolderReader.list(resolver, tree, folder))
            if (entry.name.startsWith(named("")))
                own.add(entry);
        return own;
    }

    boolean has(String name) throws IOException {
        for (FolderReader.Entry entry : files())
            if (entry.name.equals(name))
                return true;
        return false;
    }

    byte[] read(String name) throws IOException {
        try (java.io.InputStream from = resolver.openInputStream(own(name))) {
            java.io.ByteArrayOutputStream content = new java.io.ByteArrayOutputStream();
            android.os.FileUtils.copy(from, content);
            return content.toByteArray();
        }
    }

    /** Returns the name that the system has given. */
    String create(String name, byte[] content, Steps steps) throws IOException {
        checked(name);
        long start = System.nanoTime();
        Uri made = DocumentsContract.createDocument(resolver, uri(folder), "application/octet-stream", name);
        if (made == null)
            throw new IOException();
        long created = System.nanoTime();
        creating = (created - start) / 1e6;
        try (ParcelFileDescriptor file = resolver.openFileDescriptor(made, "w"); FileOutputStream to = new FileOutputStream(file.getFileDescriptor())) {
            to.write(content, 0, content.length / 2);
            steps.reached(1);
            to.write(content, content.length / 2, content.length - content.length / 2);
            steps.reached(2);
            to.getFD().sync();
        }
        writing = (System.nanoTime() - created) / 1e6;
        steps.reached(3);
        return nameOf(made);
    }

    /** Opens it with "rwt" and writes only when asked to. */
    void overwrite(String name, byte[] content, Steps steps) throws IOException {
        try (ParcelFileDescriptor file = resolver.openFileDescriptor(own(name), "rwt"); FileOutputStream to = new FileOutputStream(file.getFileDescriptor())) {
            steps.reached(1);
            to.write(content);
            to.getFD().sync();
        }
    }

    String rename(String name, String wanted) throws IOException {
        checked(wanted);
        Uri file = own(name);
        long start = System.nanoTime();
        Uri renamed = DocumentsContract.renameDocument(resolver, file, wanted);
        renaming = (System.nanoTime() - start) / 1e6;
        return nameOf(renamed == null ? file : renamed);
    }

    String moveTo(TestFolder target, String name) throws IOException {
        Uri moved = DocumentsContract.moveDocument(resolver, own(name), uri(folder), uri(target.folder));
        if (moved == null)
            throw new IOException();
        return nameOf(moved);
    }

    void delete(String name) throws IOException {
        delete(name, own(name));
    }

    private void delete(String name, Uri file) throws IOException {
        checked(name);
        long start = System.nanoTime();
        if (!DocumentsContract.deleteDocument(resolver, file))
            throw new IOException();
        deleting = (System.nanoTime() - start) / 1e6;
    }

    /** Deletes the own files and then the folder, if nothing else is in it. Returns how many files of others are left. */
    int remove() throws IOException {
        for (FolderReader.Entry entry : files()) {
            if (entry.folder)
                new TestFolder(resolver, tree, mark, entry.id).remove();
            else
                delete(entry.name, uri(entry.id));
        }
        int others = FolderReader.list(resolver, tree, folder).size();
        if (others == 0 && !DocumentsContract.deleteDocument(resolver, uri(folder)))
            throw new IOException();
        return others;
    }

    private String checked(String name) {
        if (!name.startsWith(named("")) || name.contains("/"))
            throw new SecurityException();
        return name;
    }

    private Uri own(String name) throws IOException {
        checked(name);
        for (FolderReader.Entry entry : files())
            if (entry.name.equals(name) && !entry.folder)
                return uri(entry.id);
        throw new FileNotFoundException();
    }

    private Uri uri(String document) {
        return DocumentsContract.buildDocumentUriUsingTree(tree, document);
    }

    private String nameOf(Uri document) throws IOException {
        try (android.database.Cursor row = resolver.query(document, new String[] {Document.COLUMN_DISPLAY_NAME}, null, null, null)) {
            if (row == null || !row.moveToFirst())
                throw new FileNotFoundException();
            return row.getString(0);
        }
    }
}
