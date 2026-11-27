package com.bilidownloader.qt;

import android.content.ClipData;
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
        if (Intent.ACTION_SEND.equals(action) || Intent.ACTION_VIEW.equals(action)) {
            String text = null;
            CharSequence cs = intent.getCharSequenceExtra(Intent.EXTRA_TEXT);
            if (cs != null && cs.length() > 0)
                text = cs.toString();
            // 部分 App 使用 ClipData 传递正文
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
            if ((text == null || text.isEmpty()) && intent.getData() != null)
                text = intent.getData().toString();
            if (text != null && !text.isEmpty())
                pendingSharedText = text;
        }
    }

    /** 取出并清空待处理的分享文本，没有则返回 null。 */
    public static String takeSharedText() {
        String text = pendingSharedText;
        pendingSharedText = null;
        return text;
    }
}
