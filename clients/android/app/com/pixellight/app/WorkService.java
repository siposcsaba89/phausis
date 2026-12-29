package com.pixellight.app;

import android.Manifest;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.content.pm.ServiceInfo;
import android.graphics.drawable.Icon;
import android.os.Build;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.util.Log;

/**
 * Keeps the program running in the background while it has long work, and shows how far that is. When Android refuses the service, the
 * work goes on without it. All but tell() and end() belongs to the main thread.
 */
public class WorkService extends Service {
    static final int ASK_FOR_NOTIFICATIONS = 7002;
    private static final String TAG = "PixelLight";
    private static final String CANCEL = "com.pixellight.app.CANCEL_WORK";
    private static final String CHANNEL = "work";
    private static final int NOTICE = 1;
    private static final int START_AFTER = 2000;

    private static final Handler handler = new Handler(Looper.getMainLooper());
    private static final Runnable starter = WorkService::startInWindow;
    private static Notification notice;
    private static WorkService running;
    /** Null while the app is not visible, because only a visible one may start the service. */
    private static MainActivity visible;
    private static boolean isStarting;
    private static boolean isRefused;

    private static native void cancelWork();

    static void tell(Context context, String title, String text, String cancel, String channel, int percent) {
        handler.post(() -> {
            boolean isNew = notice == null;
            notice = describe(context.getApplicationContext(), title, text, cancel, channel, percent);
            if (running != null)
                context.getSystemService(NotificationManager.class).notify(NOTICE, notice);
            else if (isNew)
                startSoon();
        });
    }

    static void end(Context context) {
        handler.post(() -> {
            notice = null;
            isRefused = false;
            stop(context);
        });
    }

    private static void stop(Context context) {
        handler.removeCallbacks(starter);
        running = null;
        isStarting = false;
        context.stopService(new Intent(context, WorkService.class));
    }

    static void appears(MainActivity activity) {
        visible = activity;
        isRefused = false;
        startSoon();
    }

    /** The last moment at which Android lets the service start. */
    static void isLeaving() {
        startNow();
    }

    static void disappears() {
        handler.removeCallbacks(starter);
        visible = null;
    }

    private static boolean isWanted() {
        return notice != null && running == null && !isStarting && !isRefused && visible != null;
    }

    private static void startSoon() {
        handler.removeCallbacks(starter);
        if (isWanted())
            handler.postDelayed(starter, START_AFTER);
    }

    private static void startNow() {
        handler.removeCallbacks(starter);
        if (!isWanted())
            return;
        try {
            // Not startForegroundService(), which ends the program when the work is done before the service has started
            isStarting = visible.startService(new Intent(visible, WorkService.class)) != null;
        } catch (IllegalStateException | SecurityException e) {
            refuse(e);
        }
    }

    private static void startInWindow() {
        startNow();
        if (visible != null)
            askForNotifications(visible);
    }

    private static void refuse(Exception reason) {
        isRefused = true;
        isStarting = false;
        Log.w(TAG, "Android refuses the service for long work", reason);
    }

    private static void askForNotifications(MainActivity activity) {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.TIRAMISU || !activity.hasWindowFocus() ||
            activity.checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) == PackageManager.PERMISSION_GRANTED)
            return;
        SharedPreferences store = activity.getSharedPreferences("work", MODE_PRIVATE);
        if (store.getBoolean("asked", false))
            return;
        store.edit().putBoolean("asked", true).apply();
        activity.requestPermissions(new String[] {Manifest.permission.POST_NOTIFICATIONS}, ASK_FOR_NOTIFICATIONS);
    }

    /** What was shown before the user has allowed it is lost. */
    static void showAgain(Context context) {
        if (running != null && notice != null)
            context.getSystemService(NotificationManager.class).notify(NOTICE, notice);
    }

    private static Notification describe(Context context, String title, String text, String cancel, String channel, int percent) {
        context.getSystemService(NotificationManager.class).createNotificationChannel(
            new NotificationChannel(CHANNEL, channel, NotificationManager.IMPORTANCE_LOW));
        PendingIntent open = PendingIntent.getActivity(context, 0, new Intent(context, MainActivity.class).setAction(Intent.ACTION_MAIN)
            .addCategory(Intent.CATEGORY_LAUNCHER), PendingIntent.FLAG_IMMUTABLE);
        Notification.Builder builder = new Notification.Builder(context, CHANNEL).setSmallIcon(R.drawable.work).setContentTitle(title)
            .setContentText(text).setProgress(100, percent, percent <= 0).setContentIntent(open).setOngoing(true).setOnlyAlertOnce(true)
            .setCategory(Notification.CATEGORY_PROGRESS).setForegroundServiceBehavior(Notification.FOREGROUND_SERVICE_IMMEDIATE);
        if (!cancel.isEmpty()) {
            PendingIntent stop = PendingIntent.getService(context, 0, new Intent(context, WorkService.class).setAction(CANCEL),
                PendingIntent.FLAG_IMMUTABLE);
            builder.addAction(new Notification.Action.Builder(Icon.createWithResource(context, R.drawable.work), cancel, stop).build());
        }
        return builder.build();
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int id) {
        if (notice == null)
            stopSelf();
        else if (intent != null && CANCEL.equals(intent.getAction()))
            cancelWork();
        else
            showInForeground();
        return START_NOT_STICKY;
    }

    private void showInForeground() {
        try {
            startForeground(NOTICE, notice, ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC);
            isStarting = false;
            running = this;
        } catch (RuntimeException e) {
            refuse(e);
            stopSelf();
        }
    }

    /** Android 15 gives six hours a day. */
    @Override
    public void onTimeout(int id, int type) {
        isRefused = true;
        stopForeground(STOP_FOREGROUND_REMOVE);
        stop(this);
    }

    @Override
    public void onDestroy() {
        if (running == this)
            running = null;
        super.onDestroy();
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }
}
