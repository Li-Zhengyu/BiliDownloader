package com.bilidownloader.qt;

import android.content.BroadcastReceiver;
import android.content.ContentResolver;
import android.content.Context;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.provider.MediaStore;

/**
 * 下载完成通知的点击/「播放」按钮：用系统播放器打开下载好的视频。
 */
public class PlayReceiver extends BroadcastReceiver {
    public static final String ACTION_PLAY = "com.bilidownloader.qt.PLAY";

    @Override
    public void onReceive(Context context, Intent intent) {
        if (intent == null || !ACTION_PLAY.equals(intent.getAction()))
            return;
        play(context, intent.getStringExtra("path"));
    }

    public static void play(Context context, String path) {
        if (path == null || path.isEmpty())
            return;
        String rel = path;
        if (rel.startsWith("/storage/emulated/0/"))
            rel = rel.substring("/storage/emulated/0/".length());
        String name = rel.substring(rel.lastIndexOf('/') + 1);

        Uri uri = null;
        try {
            ContentResolver resolver = context.getContentResolver();
            Cursor c = resolver.query(MediaStore.Video.Media.EXTERNAL_CONTENT_URI,
                    new String[]{MediaStore.Video.Media._ID},
                    MediaStore.Video.Media.DISPLAY_NAME + "=?", new String[]{name}, null);
            if (c != null) {
                if (c.moveToFirst())
                    uri = Uri.withAppendedPath(MediaStore.Video.Media.EXTERNAL_CONTENT_URI,
                            String.valueOf(c.getLong(0)));
                c.close();
            }
        } catch (Throwable ignored) {
        }

        try {
            if (uri == null) {
                uri = Uri.parse("content://com.android.externalstorage.documents/document/primary%3A"
                        + Uri.encode(rel));
            }
            Intent view = new Intent(Intent.ACTION_VIEW);
            view.setDataAndType(uri, "video/mp4");
            view.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_GRANT_READ_URI_PERMISSION);
            context.startActivity(view);
        } catch (Throwable ignored) {
        }
    }
}
