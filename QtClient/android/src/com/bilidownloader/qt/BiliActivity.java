package com.bilidownloader.qt;

import android.app.Activity;
import android.content.ClipData;
import android.content.Context;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.os.PowerManager;
import android.provider.Settings;

import org.qtproject.qt.android.bindings.QtActivity;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileWriter;
import java.text.SimpleDateFormat;
import java.util.Date;

/**
 * 自定义 Activity：捕获其他 App 通过「分享」传入的文本/链接。
 * 文本同时写入外部目录文件，避免 Activity 重建 / 进程重启导致丢失。
 */
public class BiliActivity extends QtActivity {
    private static final String BASE_DIR = "/sdcard/Android/data/com.bilidownloader.qt/files";
    private static final String PREFS_FILE = BASE_DIR + "/share_pending.txt";

    private static volatile String pendingSharedText = null;
    private static volatile BiliActivity sInstance = null;

    @Override
    public void onCreate(Bundle savedInstanceState) {
        sInstance = this;
        capture(getIntent());
        super.onCreate(savedInstanceState);
    }

    @Override
    public void onDestroy() {
        if (sInstance == this)
            sInstance = null;
        super.onDestroy();
    }

    /** 跳到系统「后台耗电/电池优化」设置，逐级回退以适配国产 ROM。 */
    public static void openBatterySettings() {
        final Activity activity = sInstance;
        if (activity == null)
            return;
        activity.runOnUiThread(new Runnable() {
            @Override
            public void run() {
                final String pkg = activity.getPackageName();
                // 1) 系统“忽略电池优化”授权对话框
                try {
                    Intent i = new Intent(Settings.ACTION_REQUEST_IGNORE_BATTERY_OPTIMIZATIONS,
                            Uri.parse("package:" + pkg));
                    activity.startActivity(i);
                    log("battery: request sent");
                    return;
                } catch (Throwable t) {
                    log("battery: request failed " + t);
                }
                // 2) 应用详情页（大多数 ROM 可在此找到耗电管理）
                try {
                    Intent i = new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS,
                            Uri.parse("package:" + pkg));
                    i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
                    activity.startActivity(i);
                    log("battery: details sent");
                    return;
                } catch (Throwable t) {
                    log("battery: details failed " + t);
                }
                // 3) 电池优化应用列表
                try {
                    activity.startActivity(new Intent(
                            Settings.ACTION_IGNORE_BATTERY_OPTIMIZATION_SETTINGS));
                    log("battery: list sent");
                } catch (Throwable t) {
                    log("battery: list failed " + t);
                }
            }
        });
    }

    /** 是否已允许忽略电池优化（即“允许后台高耗电”）。 */
    public static boolean isIgnoringBatteryOptimizations() {
        Activity activity = sInstance;
        if (activity == null)
            return false;
        try {
            PowerManager pm = (PowerManager) activity.getSystemService(Context.POWER_SERVICE);
            return pm != null && pm.isIgnoringBatteryOptimizations(activity.getPackageName());
        } catch (Throwable t) {
            return false;
        }
    }

    @Override
    public void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        setIntent(intent);
        capture(intent);
    }

    private boolean looksLikeVideo(String s) {
        if (s == null || s.isEmpty())
            return false;
        String lower = s.toLowerCase();
        return lower.contains("b23.tv") || lower.contains("bilibili.com")
                || lower.contains("bili2233.cn") || s.matches(".*BV[0-9A-Za-z]{10}.*")
                || lower.matches(".*\\bav\\d+.*");
    }

    /** 遍历所有 extras 找一个像视频链接的内容（兼容各种分享 App 的字段差异） */
    private String scanExtras(Intent intent) {
        Bundle extras = intent.getExtras();
        if (extras == null)
            return null;
        String fallback = null;
        for (String key : extras.keySet()) {
            Object value = extras.get(key);
            String text = null;
            if (value instanceof CharSequence)
                text = value.toString();
            else if (value instanceof android.net.Uri)
                text = value.toString();
            if (text == null || text.isEmpty())
                continue;
            if (looksLikeVideo(text))
                return text;
            if (fallback == null && text.length() < 300
                    && text.toLowerCase().contains("http"))
                fallback = text;
        }
        return fallback;
    }

    private void capture(Intent intent) {
        if (intent == null)
            return;
        String action = intent.getAction();
        log("capture action=" + action);
        if (!Intent.ACTION_SEND.equals(action) && !Intent.ACTION_VIEW.equals(action))
            return;

        String text = null;
        CharSequence cs = intent.getCharSequenceExtra(Intent.EXTRA_TEXT);
        if (cs != null && cs.length() > 0)
            text = cs.toString();

        if (text == null || text.isEmpty()) {
            ClipData clip = intent.getClipData();
            if (clip != null && clip.getItemCount() > 0) {
                ClipData.Item item = clip.getItemAt(0);
                if (item.getText() != null && item.getText().length() > 0)
                    text = item.getText().toString();
                else if (item.getUri() != null)
                    text = item.getUri().toString();
            }
        }
        if (text == null || text.isEmpty()) {
            CharSequence subject = intent.getCharSequenceExtra(Intent.EXTRA_SUBJECT);
            if (subject != null && subject.length() > 0)
                text = subject.toString();
        }
        if (text == null || text.isEmpty())
            text = scanExtras(intent);
        if (text == null || text.isEmpty()) {
            CharSequence title = intent.getCharSequenceExtra(Intent.EXTRA_TITLE);
            if (title != null)
                text = title.toString();
        }
        if ((text == null || text.isEmpty()) && intent.getData() != null)
            text = intent.getData().toString();

        if (text != null && !text.isEmpty()) {
            pendingSharedText = text;
            writePending(text);
            log("pending=" + text);
        }
    }

    private static void writePending(String text) {
        try {
            File dir = new File(BASE_DIR);
            if (!dir.exists())
                dir.mkdirs();
            FileWriter w = new FileWriter(PREFS_FILE, false);
            w.write(text);
            w.close();
        } catch (Throwable ignored) {
        }
    }

    /** 取出并清空待处理的分享文本（内存 → 文件兜底），没有则返回 null。 */
    public static String takeSharedText() {
        String staticText = pendingSharedText;
        pendingSharedText = null;

        // 文件始终读取并删除，避免同一内容被重复触发
        String fileText = null;
        try {
            File f = new File(PREFS_FILE);
            if (f.exists() && f.length() > 0) {
                byte[] buf = new byte[(int) Math.min(f.length(), 8192)];
                FileInputStream in = new FileInputStream(f);
                int n = in.read(buf);
                in.close();
                f.delete();
                if (n > 0)
                    fileText = new String(buf, 0, n, "UTF-8").trim();
            }
        } catch (Throwable ignored) {
        }

        String text = (staticText != null && !staticText.isEmpty()) ? staticText : fileText;
        if (text != null && !text.isEmpty())
            log("take -> " + text);
        return (text == null || text.isEmpty()) ? null : text;
    }

    private static void log(String message) {
        try {
            File dir = new File(BASE_DIR);
            if (!dir.exists())
                dir.mkdirs();
            File f = new File(dir, "share_debug.log");
            if (f.length() > 64 * 1024)
                f.delete();
            SimpleDateFormat fmt = new SimpleDateFormat("MM-dd HH:mm:ss");
            FileWriter w = new FileWriter(f, true);
            w.write(fmt.format(new Date()) + " " + message + "\n");
            w.close();
        } catch (Throwable ignored) {
        }
    }
}
