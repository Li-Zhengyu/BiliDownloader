package com.bilidownloader.qt;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.os.Build;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;

/**
 * 后台常驻前台服务：下载中、或任务列表有任务时保持进程存活，
 * 避免被系统回收导致返回应用重启；应用退到后台且无下载任务时 5 分钟后自动停止。
 */
public class BiliForegroundService extends Service {
    private static final int NOTIF_ID = 2001;
    private static final String CHANNEL_ID = "bili_service";
    private static final long IDLE_STOP_DELAY = 5 * 60 * 1000L;

    private static volatile boolean sDownloading = false;
    private static volatile boolean sAppVisible = true;
    private static volatile int sPercent = 0;
    private static volatile int sActiveCount = 0;
    private static volatile int sTaskCount = 0;
    private static volatile boolean sRunning = false;

    private static Handler sHandler;
    private static Runnable sStopRunnable;

    /** 下载状态/任务数变化时调用，维护常驻通知与前台服务。 */
    public static void updateDownload(Context context, boolean downloading, int percent,
                                      int activeCount, int taskCount) {
        if (context == null)
            return;
        // 后台也能拿到应用 Context，供悬浮窗使用
        BiliActivity.setAppContext(context);
        sDownloading = downloading;
        sPercent = percent;
        sActiveCount = activeCount;
        sTaskCount = taskCount;
        if (!downloading && taskCount <= 0) {
            stopNow(context);
            return;
        }
        ensureStarted(context);
        refresh(context);
        scheduleIdleStop(context);
    }

    /** 应用前后台切换：后台且无下载任务时开始 5 分钟倒计时停止。 */
    public static void setAppVisible(Context context, boolean visible) {
        if (context == null)
            return;
        sAppVisible = visible;
        if (visible)
            cancelIdleStop();
        else
            scheduleIdleStop(context);
    }

    private static void ensureStarted(Context context) {
        if (sRunning)
            return;
        try {
            Context app = context.getApplicationContext();
            Intent intent = new Intent(app, BiliForegroundService.class);
            if (Build.VERSION.SDK_INT >= 26)
                app.startForegroundService(intent);
            else
                app.startService(intent);
        } catch (Throwable ignored) {
        }
    }

    private static void refresh(Context context) {
        try {
            NotificationManager nm = (NotificationManager)
                    context.getSystemService(Context.NOTIFICATION_SERVICE);
            if (nm != null)
                nm.notify(NOTIF_ID, buildNotification(context));
        } catch (Throwable ignored) {
        }
    }

    private static void stopNow(Context context) {
        cancelIdleStop();
        try {
            context.stopService(new Intent(context, BiliForegroundService.class));
        } catch (Throwable ignored) {
        }
    }

    private static void scheduleIdleStop(Context context) {
        if (sDownloading || sAppVisible) {
            cancelIdleStop();
            return;
        }
        cancelIdleStop();
        final Context app = context.getApplicationContext();
        sHandler = new Handler(Looper.getMainLooper());
        sStopRunnable = new Runnable() {
            @Override
            public void run() {
                if (!sDownloading && !sAppVisible)
                    stopNow(app);
            }
        };
        sHandler.postDelayed(sStopRunnable, IDLE_STOP_DELAY);
    }

    private static void cancelIdleStop() {
        if (sHandler != null && sStopRunnable != null)
            sHandler.removeCallbacks(sStopRunnable);
        sStopRunnable = null;
    }

    private static void createChannel(Context context) {
        if (Build.VERSION.SDK_INT < 26)
            return;
        try {
            NotificationManager nm = (NotificationManager)
                    context.getSystemService(Context.NOTIFICATION_SERVICE);
            if (nm == null)
                return;
            NotificationChannel channel = new NotificationChannel(CHANNEL_ID, "后台运行",
                    NotificationManager.IMPORTANCE_LOW);
            channel.setShowBadge(false);
            nm.createNotificationChannel(channel);
        } catch (Throwable ignored) {
        }
    }

    private static Notification buildNotification(Context context) {
        createChannel(context);

        Intent launch = context.getPackageManager().getLaunchIntentForPackage(context.getPackageName());
        PendingIntent contentIntent = null;
        if (launch != null) {
            launch.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            int flags = PendingIntent.FLAG_UPDATE_CURRENT;
            if (Build.VERSION.SDK_INT >= 23)
                flags |= PendingIntent.FLAG_IMMUTABLE;
            contentIntent = PendingIntent.getActivity(context, 0, launch, flags);
        }

        Notification.Builder builder;
        if (Build.VERSION.SDK_INT >= 26)
            builder = new Notification.Builder(context, CHANNEL_ID);
        else
            builder = new Notification.Builder(context);

        builder.setSmallIcon(android.R.drawable.stat_sys_download);
        if (sDownloading) {
            builder.setContentTitle(sActiveCount > 1
                    ? "正在下载 " + sActiveCount + " 个任务" : "正在下载");
            builder.setContentText(sPercent + "% · 点击返回应用");
            builder.setProgress(100, sPercent, false);
        } else {
            builder.setContentTitle("B站下载器");
            builder.setContentText("任务列表有 " + sTaskCount + " 个任务，后台保持运行");
        }
        if (contentIntent != null)
            builder.setContentIntent(contentIntent);
        builder.setOngoing(true);
        builder.setOnlyAlertOnce(true);
        return builder.build();
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        sRunning = true;
        try {
            createChannel(this);
            startForeground(NOTIF_ID, buildNotification(this));
        } catch (Throwable t) {
            sRunning = false;
            stopSelf();
        }
        return START_NOT_STICKY;
    }

    @Override
    public void onDestroy() {
        sRunning = false;
        cancelIdleStop();
        super.onDestroy();
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }
}
