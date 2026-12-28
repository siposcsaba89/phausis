package com.pixellight.app;

import android.content.Context;
import android.content.pm.PackageManager;
import android.content.res.AssetManager;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

/** Texts, fonts, colour profiles and lens data, copied from the package because our libraries open them as ordinary files. */
class ProgramFiles {
    private static final String NAME = "program";

    private final Context context;
    private final File folder;

    ProgramFiles(Context context) {
        this.context = context;
        folder = new File(context.getFilesDir(), NAME);
    }

    /** Copies them once after each installation. */
    void prepare() throws IOException, PackageManager.NameNotFoundException {
        long installed = context.getPackageManager().getPackageInfo(context.getPackageName(), 0).lastUpdateTime;
        byte[] wanted = Long.toString(installed).getBytes(StandardCharsets.UTF_8);
        File mark = new File(context.getFilesDir(), "program_version");
        if (mark.exists() && java.util.Arrays.equals(Files.readAllBytes(mark.toPath()), wanted))
            return;
        remove(folder);
        copy(NAME, folder);
        Files.write(mark.toPath(), wanted);
    }

    private static void remove(File file) throws IOException {
        File[] inside = file.listFiles();
        if (inside != null)
            for (File entry : inside)
                remove(entry);
        Files.deleteIfExists(file.toPath());
    }

    private void copy(String name, File target) throws IOException {
        AssetManager assets = context.getAssets();
        String[] inside = assets.list(name);
        if (inside.length > 0) {
            Files.createDirectories(target.toPath());
            for (String entry : inside)
                copy(name + "/" + entry, new File(target, entry));
            return;
        }
        try (InputStream from = assets.open(name)) {
            Files.copy(from, target.toPath());
        }
    }
}
