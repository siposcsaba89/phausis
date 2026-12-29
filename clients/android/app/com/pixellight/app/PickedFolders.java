package com.pixellight.app;

import android.content.ContentProviderClient;
import android.content.ContentResolver;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.UriPermission;
import android.database.Cursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.os.RemoteException;
import android.os.storage.StorageManager;
import android.os.storage.StorageVolume;
import android.provider.DocumentsContract;
import android.provider.DocumentsContract.Document;
import android.system.OsConstants;
import android.util.Log;
import java.io.FileNotFoundException;
import java.util.ArrayList;
import java.util.List;

/**
 * The folders that the user has picked in the dialog of Android, by made-up paths. C++ calls it from any thread through
 * clients/picked/src/documents.cpp and gets an error of errno below zero.
 *
 * Only for Android's own provider of drives, whose document ids are the drive and the path. So an id is known without searching
 * a folder, which would list all of it.
 */
public class PickedFolders {
    static final String PROVIDER = "com.android.externalstorage.documents";
    private static final String TOP = "/picked/";
    private static final String TAG = "PixelLight";
    private static final int ACCESS = Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION;
    private static final String[] COLUMNS = {Document.COLUMN_DISPLAY_NAME, Document.COLUMN_MIME_TYPE, Document.COLUMN_SIZE,
        Document.COLUMN_LAST_MODIFIED};
    /** Android looks for a free name and then takes it, so two of our threads must not do that at once. */
    private static final Object CHANGE = new Object();

    private static class Failure extends Exception {
        final int error;

        Failure(int error) {
            this.error = error;
        }
    }

    private interface Step {
        int run() throws Failure, FileNotFoundException;
    }

    private final Context context;
    private final ContentResolver resolver;
    private final SharedPreferences store;
    private volatile List<Uri> allowed = new ArrayList<>();

    public PickedFolders(Context context) {
        this.context = context;
        resolver = context.getContentResolver();
        store = context.getSharedPreferences("picked_folders", Context.MODE_PRIVATE);
        roots();
    }

    public native void connect();

    /** All that were ever picked, in this order, also those that are missing now. */
    synchronized List<String> roots() {
        List<Uri> trees = new ArrayList<>();
        List<String> roots = new ArrayList<>();
        for (UriPermission permission : resolver.getPersistedUriPermissions())
            if (permission.isReadPermission() && DocumentsContract.isTreeUri(permission.getUri()))
                trees.add(permission.getUri());
        allowed = trees;
        for (String root : store.getString("roots", "").split("\n"))
            if (!root.isEmpty())
                roots.add(root);
        return roots;
    }

    /** Keeps the permission after a restart. Null for a place that is not on a drive, such as a cloud. */
    synchronized String keep(Uri tree) {
        if (!PROVIDER.equals(tree.getAuthority()))
            return null;
        String path = pathOf(DocumentsContract.getTreeDocumentId(tree));
        List<String> roots = roots();
        if (treeOf(path) != null)
            return path;
        resolver.takePersistableUriPermission(tree, ACCESS);
        if (!roots.contains(path)) {
            roots.add(path);
            store.edit().putString("roots", String.join("\n", roots)).commit();
        }
        roots();
        return path;
    }

    /** The name of the folder, and of its drive when that is not the storage of the device itself. */
    String label(String root) {
        String id = idOf(root);
        String drive = id.substring(0, id.indexOf(':'));
        String name = nameOf(root);
        for (StorageVolume volume : context.getSystemService(StorageManager.class).getStorageVolumes())
            if (drive.equals(volume.getUuid()))
                return name.equals(drive) ? volume.getDescription(context) : name + " (" + volume.getDescription(context) + ")";
        return name;
    }

    boolean isThere(String path) {
        try {
            return find(path) != null;
        } catch (Failure e) {
            return false;
        }
    }

    static boolean isPicked(String path) {
        return path.startsWith(TOP);
    }

    static String idOf(String path) {
        String inside = path.substring(TOP.length());
        int end = inside.indexOf('/');
        return end < 0 ? inside + ":" : inside.substring(0, end) + ":" + inside.substring(end + 1);
    }

    /** Null for a file outside of the picked folders. */
    String pathInside(Uri document) {
        String path = pathOf(DocumentsContract.getDocumentId(document));
        return PROVIDER.equals(document.getAuthority()) && treeOf(path) != null ? path : null;
    }

    private static String pathOf(String id) {
        String path = TOP + id.replaceFirst(":", "/");
        return path.endsWith("/") ? path.substring(0, path.length() - 1) : path;
    }

    private static String nameOf(String path) {
        return path.substring(path.lastIndexOf('/') + 1);
    }

    private static String nameOf(Uri document) {
        return nameOf(pathOf(DocumentsContract.getDocumentId(document)));
    }

    private static String folderOf(String path) {
        return path.substring(0, path.lastIndexOf('/'));
    }

    private Uri treeOf(String path) {
        for (Uri tree : allowed) {
            String root = pathOf(DocumentsContract.getTreeDocumentId(tree));
            if (path.equals(root) || path.startsWith(root + "/"))
                return tree;
        }
        return null;
    }

    private Uri uriOf(String path) throws Failure {
        Uri tree = treeOf(path);
        if (tree == null)
            throw new Failure(OsConstants.EACCES);
        return DocumentsContract.buildDocumentUriUsingTree(tree, idOf(path));
    }

    /**
     * Null only when Android has said that the document is not there. Anything else that goes wrong is a failure, because a file
     * that counts as missing could be written anew.
     */
    private Cursor query(Uri uri, String[] columns) throws Failure {
        try (ContentProviderClient client = resolver.acquireUnstableContentProviderClient(PROVIDER)) {
            if (client == null)
                throw new Failure(OsConstants.EIO);
            return client.query(uri, columns, null, null, null);
        } catch (SecurityException e) {
            throw new Failure(OsConstants.EACCES);
        } catch (IllegalArgumentException e) {
            if (String.valueOf(e.getMessage()).contains("FileNotFoundException"))
                return null;
            throw failure(e);
        } catch (RemoteException | RuntimeException e) {
            throw failure(e);
        }
    }

    private static Failure failure(Exception e) {
        Log.w(TAG, "A picked folder does not answer", e);
        return new Failure(OsConstants.EIO);
    }

    /** The mime type and the flags, or null. */
    private Object[] find(String path) throws Failure {
        try (Cursor row = query(uriOf(path), new String[] {Document.COLUMN_MIME_TYPE, Document.COLUMN_FLAGS})) {
            return row == null || !row.moveToFirst() ? null : new Object[] {row.getString(0), row.getInt(1)};
        }
    }

    private static boolean isFolder(Object[] found) {
        return Document.MIME_TYPE_DIR.equals(found[0]);
    }

    /** A missing file, or a missing folder that was picked, such as one on a drive that was pulled. */
    private Failure missing(String path) throws Failure {
        Uri tree = treeOf(path);
        boolean hasRoot = tree != null && find(pathOf(DocumentsContract.getTreeDocumentId(tree))) != null;
        return new Failure(hasRoot ? OsConstants.ENOENT : OsConstants.ENODEV);
    }

    /** The names, and for each: 1 for a folder, the size, the time. Or null and an error. */
    public Object[] read(String path, boolean inside) {
        try {
            Uri uri = uriOf(path);
            try (Cursor rows = query(inside ? DocumentsContract.buildChildDocumentsUriUsingTree(uri, idOf(path)) : uri, COLUMNS)) {
                if (rows == null || (!inside && rows.getCount() == 0))
                    throw missing(path);
                String[] names = new String[rows.getCount()];
                long[] numbers = new long[names.length * 3];
                for (int i = 0; rows.moveToNext(); ++i) {
                    names[i] = rows.getString(0);
                    numbers[i * 3] = Document.MIME_TYPE_DIR.equals(rows.getString(1)) ? 1 : 0;
                    numbers[i * 3 + 1] = rows.getLong(2);
                    numbers[i * 3 + 2] = rows.getLong(3);
                }
                return new Object[] {names, numbers};
            }
        } catch (Failure e) {
            return new Object[] {null, new long[] {e.error}};
        }
    }

    private int run(Step step) {
        try {
            return step.run();
        } catch (Failure e) {
            return -e.error;
        } catch (SecurityException e) {
            return -OsConstants.EACCES;
        } catch (FileNotFoundException | RuntimeException e) {
            String reason = String.valueOf(e.getMessage());
            boolean refused = reason.contains("EACCES") || reason.contains("EROFS") || reason.contains("EPERM");
            return refused ? -OsConstants.EACCES : -failure(e).error;
        }
    }

    public int open(String path, boolean writes, boolean isNew) {
        return run(() -> {
            if (!writes)
                return openForReading(path);
            Object[] found = isNew ? null : find(path);
            if (found != null && isFolder(found))
                throw new Failure(OsConstants.EISDIR);
            Uri file = found == null ? create(path, "application/octet-stream") : uriOf(path);
            return resolver.openFileDescriptor(file, "wt").detachFd();
        });
    }

    /** For reading. */
    ParcelFileDescriptor openDocument(String path) throws FileNotFoundException {
        try {
            return resolver.openFileDescriptor(uriOf(path), "r");
        } catch (Failure | SecurityException | IllegalArgumentException e) {
            throw new FileNotFoundException("The picked folder does not give the file");
        }
    }

    private int openForReading(String path) throws Failure, FileNotFoundException {
        try {
            return resolver.openFileDescriptor(uriOf(path), "r").detachFd();
        } catch (FileNotFoundException | IllegalArgumentException e) {
            if (find(path) == null)
                throw missing(path);
            throw e;
        }
    }

    public int createFolder(String path) {
        return run(() -> {
            create(path, Document.MIME_TYPE_DIR);
            return 0;
        });
    }

    /** For a taken name Android makes "name (1)" and tells no error, so that is taken back. */
    private Uri create(String path, String type) throws Failure, FileNotFoundException {
        synchronized (CHANGE) {
            if (find(path) != null)
                throw new Failure(OsConstants.EEXIST);
            Object[] folder = find(folderOf(path));
            if (folder == null)
                throw missing(folderOf(path));
            if (!isFolder(folder))
                throw new Failure(OsConstants.ENOENT);
            if (((int) folder[1] & Document.FLAG_DIR_SUPPORTS_CREATE) == 0)
                throw new Failure(OsConstants.EACCES);
            Uri created = DocumentsContract.createDocument(resolver, uriOf(folderOf(path)), type, nameOf(path));
            if (created == null)
                throw new Failure(OsConstants.EIO);
            if (nameOf(created).equals(nameOf(path)))
                return created;
            DocumentsContract.deleteDocument(resolver, created);
            throw new Failure(find(path) != null ? OsConstants.EEXIST : OsConstants.EINVAL);
        }
    }

    public int rename(String from, String to) {
        return run(() -> {
            synchronized (CHANGE) {
                if (find(from) == null)
                    throw missing(from);
                if (find(to) != null)
                    throw new Failure(OsConstants.EEXIST);
                if (folderOf(from).equals(folderOf(to)))
                    giveName(from, to);
                else
                    move(from, to);
                return 0;
            }
        });
    }

    private void giveName(String from, String to) throws Failure, FileNotFoundException {
        Uri renamed = DocumentsContract.renameDocument(resolver, uriOf(from), nameOf(to));
        if (renamed == null)
            throw new Failure(OsConstants.EIO);
        if (nameOf(renamed).equals(nameOf(to)))
            return;
        Uri back = DocumentsContract.renameDocument(resolver, renamed, nameOf(from));
        if (back == null || !nameOf(back).equals(nameOf(from)))
            Log.e(TAG, "A file could not get its name back");
        throw new Failure(find(to) != null ? OsConstants.EEXIST : OsConstants.EINVAL);
    }

    private void move(String from, String to) throws Failure, FileNotFoundException {
        String moved = folderOf(to) + "/" + nameOf(from);
        if (!moved.equals(to) && find(moved) != null)
            throw new Failure(OsConstants.ENOTSUP);
        if (find(folderOf(to)) == null)
            throw missing(folderOf(to));
        changeFolder(from, moved);
        if (moved.equals(to))
            return;
        boolean isNamed = false;
        try {
            giveName(moved, to);
            isNamed = true;
        } finally {
            if (!isNamed && find(moved) != null)
                changeFolder(moved, from);
        }
    }

    /** Android refuses a taken name here. */
    private void changeFolder(String from, String to) throws Failure, FileNotFoundException {
        if (DocumentsContract.moveDocument(resolver, uriOf(from), uriOf(folderOf(from)), uriOf(folderOf(to))) == null)
            throw new Failure(OsConstants.EIO);
    }

    public int remove(String path) {
        return run(() -> {
            synchronized (CHANGE) {
                Object[] found = find(path);
                if (found == null)
                    throw missing(path);
                if (isFolder(found)) // Android would delete all that is in it
                    throw new Failure(OsConstants.EISDIR);
                return DocumentsContract.deleteDocument(resolver, uriOf(path)) ? 0 : -OsConstants.EIO;
            }
        });
    }
}
