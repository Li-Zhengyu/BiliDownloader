package com.bilidownloader.qt;

import android.content.ClipData;
import android.content.Intent;
import android.os.Bundle;

import org.qtproject.qt.android.bindings.QtActivity;

import java.io.File;
import java.io.FileWriter;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Set;

/**
 * 自定义 Activity：捕获其他 App 通过「分享」传入的文本/链接。
 * C++ 侧通过静态方法 takeSharedText() 轮询获取。
 */
public class BiliActivity extends QtActivity {
    private static volatile String pendingSharedText = null;
    private static final String TAG = "BiliShare";

    @Override
    public void onCreate(Bundle savedInstanceState) {
        capture(getIntent());
        super.onCreate(savedInstanceState);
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
            if (fallback == null && text.length() < 300 && lowerContainsHttp(text))
                fallback = text;
        }
        return fallback;
    }

    private boolean lowerContainsHttp(String s) {
        return s.toLowerCase().contains("http");
    }

    private void capture(Intent intent) {
        log("capture action=" + (intent == null ? "null" : intent.getAction()));
        if (intent == null)
            return;
        String action = intent.getAction();
        if (!Intent.ACTION_SEND.equals(action) && !Intent.ACTION_VIEW.equals(action))
            return;

        String text = null;
        CharSequence cs = intent.getCharSequenceExtra(Intent.EXTRA_TEXT);
        if (cs != null && cs.length() > 0)
            text = cs.toString();
        log("extraText=" + text);

        if (text == null || text.isEmpty()) {
            ClipData clip = intent.getClipData();
            if (clip != null && clip.getItemCount() > 0) {
                ClipData.Item item = clip.getItemAt(0);
                if (item.getText() != null && item.getText().length() > 0)
                    text = item.getText().toString();
                else if (item.getUri() != null)
                    text = item.getUri().toString();
            }
            log("clipText=" + text);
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
            log("pending=" + text);
        }
    }

    private static void log(String message) {
        try {
            File dir = new File("/sdcard/Android/data/com.bilidownloader.qt/files");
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

    /** 取出并清空待处理的分享文本，没有则返回 null。 */
    public static String takeSharedText() {
        String text = pendingSharedText;
        pendingSharedText = null;
        return text;
    }
}
