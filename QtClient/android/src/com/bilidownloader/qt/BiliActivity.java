package com.bilidownloader.qt;

import android.content.Intent;
import android.os.Bundle;

import org.qtproject.qt.android.bindings.QtActivity;

/**
 * 自定义 Activity：捕获其他 App 通过「分享」传入的文本/链接。
 * C++ 侧通过静态方法 takeSharedText() 轮询获取。
 */
public class BiliActivity extends QtActivity {
    private static volatile String pendingSharedText = null;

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

    private void capture(Intent intent) {
        if (intent == null)
            return;
        String action = intent.getAction();
        if (Intent.ACTION_SEND.equals(action)) {
            String text = intent.getStringExtra(Intent.EXTRA_TEXT);
            if (text == null)
                text = intent.getStringExtra("android.intent.extra.SUBJECT");
            if (text != null && !text.isEmpty())
                pendingSharedText = text;
        } else if (Intent.ACTION_VIEW.equals(action) && intent.getData() != null) {
            pendingSharedText = intent.getData().toString();
        }
    }

    /** 取出并清空待处理的分享文本，没有则返回 null。 */
    public static String takeSharedText() {
        String text = pendingSharedText;
        pendingSharedText = null;
        return text;
    }
}
